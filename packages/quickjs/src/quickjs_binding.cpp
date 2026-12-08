/*
 * anybind binding for quickjs-ng (sandboxed JavaScript engine).
 * SPDX-License-Identifier: MIT
 */
#include <anybind/anybind.h>
#include <quickjs.h>
#include <stddef.h>
#include <stdint.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/* Option bags and result structs exported as plain JS objects. */

struct SandboxOptions {
  size_t memoryLimit = 16 * 1024 * 1024;
  size_t maxStackSize = 512 * 1024;
  uint32_t timeoutMs = 0;  // 0 disables the default timeout
};
ANYBIND_STRUCT_DEFAULTS(SandboxOptions, memoryLimit, maxStackSize, timeoutMs);

struct EvalOptions {
  std::string filename = "<eval>";
  bool module = false;
  bool strict = false;
  std::optional<uint32_t> timeoutMs = std::nullopt;
};
ANYBIND_STRUCT_DEFAULTS(EvalOptions, filename, module, strict, timeoutMs);

struct MemoryUsage {
  int64_t mallocSize;
  std::optional<int64_t> mallocLimit;
  int64_t memoryUsedSize;
  int64_t objCount;
  int64_t strCount;
};
ANYBIND_STRUCT(MemoryUsage, mallocSize, mallocLimit, memoryUsedSize, objCount, strCount);

namespace {

constexpr int kMaxConvertDepth = 64;
constexpr int64_t kMaxSafeInt = (int64_t{1} << 53) - 1;

using Clock = std::chrono::steady_clock;

/* RAII wrapper for a QuickJS JSValue. */
class QjsVal {
 public:
  QjsVal(JSContext* ctx, JSValue val) noexcept : ctx_(ctx), val_(val) {}
  ~QjsVal() {
    if (ctx_) JS_FreeValue(ctx_, val_);
  }

  QjsVal(const QjsVal&) = delete;
  QjsVal& operator=(const QjsVal&) = delete;

  QjsVal(QjsVal&& other) noexcept : ctx_(other.ctx_), val_(other.val_) {
    other.ctx_ = nullptr;
    other.val_ = JS_UNDEFINED;
  }

  JSValue get() const noexcept { return val_; }
  JSValue release() noexcept {
    ctx_ = nullptr;
    JSValue out = val_;
    val_ = JS_UNDEFINED;
    return out;
  }

 private:
  JSContext* ctx_;
  JSValue val_;
};

std::string qjs_to_string(JSContext* ctx, JSValueConst val) {
  size_t len = 0;
  const char* s = JS_ToCStringLen(ctx, &len, val);
  if (!s) return {};
  std::string out(s, len);
  JS_FreeCString(ctx, s);
  return out;
}

/* Extracts a QuickJS exception into an anybind::js_error, preserving name and stack. */
anybind::js_error extract_qjs_error(JSContext* ctx) {
  QjsVal ex(ctx, JS_GetException(ctx));
  if (!JS_IsObject(ex.get())) {
    return anybind::js_error("Error", qjs_to_string(ctx, ex.get()));
  }

  std::string name = "Error";
  std::string message;
  std::string stack;

  QjsVal name_v(ctx, JS_GetPropertyStr(ctx, ex.get(), "name"));
  if (!JS_IsUndefined(name_v.get()) && !JS_IsNull(name_v.get())) {
    name = qjs_to_string(ctx, name_v.get());
  }

  QjsVal msg_v(ctx, JS_GetPropertyStr(ctx, ex.get(), "message"));
  if (!JS_IsUndefined(msg_v.get()) && !JS_IsNull(msg_v.get())) {
    message = qjs_to_string(ctx, msg_v.get());
  } else {
    message = qjs_to_string(ctx, ex.get());
  }

  QjsVal stack_v(ctx, JS_GetPropertyStr(ctx, ex.get(), "stack"));
  if (!JS_IsUndefined(stack_v.get()) && !JS_IsNull(stack_v.get())) {
    stack = qjs_to_string(ctx, stack_v.get());
  }

  return anybind::js_error(std::move(name), std::move(message), std::move(stack));
}

/* Bidirectional conversion between host Node-API values and QuickJS values (JS thread only). */

anybind::value qjs_to_napi(napi_env env, JSContext* ctx, JSValueConst val, int depth = 0) {
  if (depth > kMaxConvertDepth) {
    throw std::runtime_error(
        "quickjs: value exceeds maximum conversion depth (circular reference?)");
  }

  if (JS_IsUndefined(val)) return anybind::value::undefined(env);
  if (JS_IsNull(val)) return anybind::value::null(env);
  if (JS_IsBool(val)) return anybind::value::from(env, JS_ToBool(ctx, val) != 0);

  if (JS_IsNumber(val)) {
    double d = 0.0;
    if (JS_ToFloat64(ctx, &d, val) < 0) throw extract_qjs_error(ctx);
    return anybind::value::from(env, d);
  }

  if (JS_IsBigInt(val)) {
    int64_t i64 = 0;
    if (JS_ToBigInt64(ctx, &i64, val) < 0) throw extract_qjs_error(ctx);
    napi_value out = nullptr;
    if (napi_create_bigint_int64(env, i64, &out) != napi_ok) {
      throw std::runtime_error("quickjs: failed to create host bigint");
    }
    return anybind::value(env, out);
  }

  if (JS_IsString(val)) {
    return anybind::value::from(env, qjs_to_string(ctx, val));
  }

  if (JS_IsObject(val)) {
    // Uint8Array -> host Uint8Array copy
    if (JS_GetTypedArrayType(val) == JS_TYPED_ARRAY_UINT8) {
      size_t size = 0;
      uint8_t* ptr = JS_GetUint8Array(ctx, &size, val);
      if (!ptr && size > 0) throw extract_qjs_error(ctx);
      return anybind::value::from(env, anybind::bytes(ptr, size));
    }

    // Array -> host Array
    if (JS_IsArray(val)) {
      QjsVal len_v(ctx, JS_GetPropertyStr(ctx, val, "length"));
      uint32_t len = 0;
      if (JS_ToUint32(ctx, &len, len_v.get()) < 0) throw extract_qjs_error(ctx);
      napi_value arr = nullptr;
      if (napi_create_array_with_length(env, len, &arr) != napi_ok) {
        throw std::runtime_error("quickjs: failed to create host array");
      }
      for (uint32_t i = 0; i < len; ++i) {
        QjsVal elem(ctx, JS_GetPropertyUint32(ctx, val, i));
        if (JS_IsException(elem.get())) throw extract_qjs_error(ctx);
        anybind::value host_elem = qjs_to_napi(env, ctx, elem.get(), depth + 1);
        if (napi_set_element(env, arr, i, host_elem.raw()) != napi_ok) {
          throw std::runtime_error("quickjs: failed to set host array element");
        }
      }
      return anybind::value(env, arr);
    }

    // Plain object -> host object (own enumerable string keys)
    JSPropertyEnum* props = nullptr;
    uint32_t count = 0;
    if (JS_GetOwnPropertyNames(ctx, &props, &count, val, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) <
        0) {
      throw extract_qjs_error(ctx);
    }

    struct PropGuard {
      JSContext* c;
      JSPropertyEnum* p;
      uint32_t n;
      ~PropGuard() {
        for (uint32_t i = 0; i < n; ++i) JS_FreeAtom(c, p[i].atom);
        js_free(c, p);
      }
    } guard{ctx, props, count};

    auto obj = anybind::object::create(env);
    for (uint32_t i = 0; i < count; ++i) {
      const char* key = JS_AtomToCString(ctx, props[i].atom);
      if (!key) throw extract_qjs_error(ctx);
      std::string key_str(key);
      JS_FreeCString(ctx, key);

      QjsVal prop(ctx, JS_GetProperty(ctx, val, props[i].atom));
      if (JS_IsException(prop.get())) throw extract_qjs_error(ctx);
      obj.set(key_str, qjs_to_napi(env, ctx, prop.get(), depth + 1));
    }
    return obj;
  }

  return anybind::value::undefined(env);
}

JSValue napi_to_qjs(napi_env env, JSContext* ctx, anybind::value val, int depth = 0) {
  if (depth > kMaxConvertDepth) {
    return JS_ThrowRangeError(ctx, "value exceeds maximum conversion depth (circular reference?)");
  }

  if (val.is_undefined()) return JS_UNDEFINED;
  if (val.is_null()) return JS_NULL;
  if (val.is_boolean()) return JS_NewBool(ctx, val.as<bool>());
  if (val.is_number()) return JS_NewFloat64(ctx, val.as<double>());

  if (val.is_bigint()) {
    int64_t i64 = 0;
    bool lossless = false;
    if (napi_get_value_bigint_int64(env, val.raw(), &i64, &lossless) != napi_ok || !lossless) {
      return JS_ThrowRangeError(ctx, "bigint value outside int64 range");
    }
    return JS_NewBigInt64(ctx, i64);
  }

  if (val.is_string()) {
    std::string s = val.as<std::string>();
    return JS_NewStringLen(ctx, s.data(), s.size());
  }

  if (val.is_array()) {
    uint32_t len = 0;
    if (napi_get_array_length(env, val.raw(), &len) != napi_ok) {
      return JS_ThrowInternalError(ctx, "failed to read host array length");
    }
    QjsVal arr(ctx, JS_NewArray(ctx));
    if (JS_IsException(arr.get())) return JS_EXCEPTION;
    for (uint32_t i = 0; i < len; ++i) {
      napi_value elem = nullptr;
      if (napi_get_element(env, val.raw(), i, &elem) != napi_ok) {
        return JS_ThrowInternalError(ctx, "failed to read host array element");
      }
      JSValue q_elem = napi_to_qjs(env, ctx, anybind::value(env, elem), depth + 1);
      if (JS_IsException(q_elem)) return JS_EXCEPTION;
      if (JS_SetPropertyUint32(ctx, arr.get(), i, q_elem) < 0) return JS_EXCEPTION;
    }
    return arr.release();
  }

  if (val.is_object()) {
    bool is_ta = false;
    bool is_ab = false;
    napi_is_typedarray(env, val.raw(), &is_ta);
    napi_is_arraybuffer(env, val.raw(), &is_ab);
    if (is_ta || is_ab) {
      anybind::bytes b = val.as<anybind::bytes>();
      return JS_NewUint8ArrayCopy(ctx, b.data(), b.size());
    }

    QjsVal obj(ctx, JS_NewObject(ctx));
    if (JS_IsException(obj.get())) return JS_EXCEPTION;
    anybind::object host_obj(env, val.raw());
    for (const std::string& key : host_obj.keys()) {
      JSValue q_prop = napi_to_qjs(env, ctx, host_obj.get(key), depth + 1);
      if (JS_IsException(q_prop)) return JS_EXCEPTION;
      if (JS_SetPropertyStr(ctx, obj.get(), key.c_str(), q_prop) < 0) return JS_EXCEPTION;
    }
    return obj.release();
  }

  return JS_UNDEFINED;
}

/* Scoped bridge active only while synchronous eval runs on the JS thread. */
struct HostCallBridge {
  napi_env env;
  const std::vector<anybind::ref<anybind::function>>& fns;

  JSValue invoke(JSContext* ctx, int magic, int argc, JSValueConst* argv) {
    if (magic < 0 || static_cast<size_t>(magic) >= fns.size()) {
      return JS_ThrowInternalError(ctx, "invalid host function index");
    }
    auto fn = fns[static_cast<size_t>(magic)].get();
    if (!fn) {
      return JS_ThrowInternalError(ctx, "host function is no longer available");
    }

    napi_handle_scope scope = nullptr;
    if (napi_open_handle_scope(env, &scope) != napi_ok) {
      return JS_ThrowInternalError(ctx, "failed to open napi handle scope");
    }
    struct ScopeGuard {
      napi_env e;
      napi_handle_scope s;
      ~ScopeGuard() { napi_close_handle_scope(e, s); }
    } guard{env, scope};

    try {
      std::vector<napi_value> host_args;
      host_args.reserve(static_cast<size_t>(argc));
      for (int i = 0; i < argc; ++i) {
        host_args.push_back(qjs_to_napi(env, ctx, argv[i]).raw());
      }

      napi_value undef = nullptr;
      napi_get_undefined(env, &undef);
      napi_value host_ret = nullptr;
      const napi_status status =
          napi_call_function(env, undef, fn->raw(), host_args.size(),
                             host_args.empty() ? nullptr : host_args.data(), &host_ret);

      if (status == napi_pending_exception) {
        napi_value ex = nullptr;
        napi_get_and_clear_last_exception(env, &ex);
        std::string msg = "host function threw an exception";
        if (ex) {
          anybind::value ex_val(env, ex);
          bool extracted = false;
          if (ex_val.is_object()) {
            anybind::value ex_msg = anybind::object(env, ex).get("message");
            if (ex_msg.is_string()) {
              msg = ex_msg.as<std::string>();
              extracted = true;
            }
          }
          if (!extracted) {
            napi_value ex_str = nullptr;
            if (napi_coerce_to_string(env, ex, &ex_str) == napi_ok) {
              msg = anybind::value(env, ex_str).as<std::string>();
            }
          }
        }
        return JS_ThrowInternalError(ctx, "%s", msg.c_str());
      }
      if (status != napi_ok) {
        return JS_ThrowInternalError(ctx, "host function call failed");
      }
      return napi_to_qjs(env, ctx, anybind::value(env, host_ret));
    } catch (const std::exception& e) {
      return JS_ThrowInternalError(ctx, "%s", e.what());
    }
  }
};

/*
 * Pure QuickJS engine state without any Node-API handles, so it can safely
 * outlive the JS wrapper on a worker thread inside `anybind::async`.
 */
struct Engine {
  std::mutex mutex;
  JSRuntime* rt = nullptr;
  JSContext* ctx = nullptr;
  uint32_t default_timeout_ms = 0;

  // Interrupt deadline checked by QuickJS's interrupt handler.
  bool has_deadline = false;
  Clock::time_point deadline{};
  std::atomic<bool> interrupt_requested{false};

  // Non-null only while a synchronous call on the JS thread holds `mutex`.
  HostCallBridge* active_bridge = nullptr;

  explicit Engine(const SandboxOptions& opts) : default_timeout_ms(opts.timeoutMs) {
    rt = JS_NewRuntime();
    if (!rt) throw std::bad_alloc();
    if (opts.memoryLimit > 0) JS_SetMemoryLimit(rt, opts.memoryLimit);
    if (opts.maxStackSize > 0) JS_SetMaxStackSize(rt, opts.maxStackSize);
    JS_SetRuntimeOpaque(rt, this);
    JS_SetInterruptHandler(rt, &Engine::on_interrupt, this);

    ctx = JS_NewContext(rt);
    if (!ctx) {
      JS_FreeRuntime(rt);
      rt = nullptr;
      throw std::bad_alloc();
    }
  }

  ~Engine() { close_locked(); }

  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  void close_locked() noexcept {
    if (ctx) {
      JS_FreeContext(ctx);
      ctx = nullptr;
    }
    if (rt) {
      JS_FreeRuntime(rt);
      rt = nullptr;
    }
  }

  void require_open_locked() const {
    if (!rt || !ctx) throw std::runtime_error("quickjs: sandbox has been disposed");
  }

  static int on_interrupt(JSRuntime*, void* opaque) {
    auto* self = static_cast<Engine*>(opaque);
    if (self->interrupt_requested.load(std::memory_order_relaxed)) return 1;
    if (self->has_deadline && Clock::now() >= self->deadline) return 1;
    return 0;
  }

  struct DeadlineScope {
    Engine& eng;
    DeadlineScope(Engine& e, uint32_t timeout_ms) : eng(e) {
      eng.interrupt_requested.store(false, std::memory_order_relaxed);
      if (timeout_ms > 0) {
        eng.has_deadline = true;
        eng.deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
      } else {
        eng.has_deadline = false;
      }
    }
    ~DeadlineScope() { eng.has_deadline = false; }
  };

  /* Drains microtasks and unwraps a settled Promise result. Caller holds `mutex`. */
  QjsVal finish_eval_locked(QjsVal result) {
    if (JS_IsException(result.get())) throw extract_qjs_error(ctx);

    JSContext* job_ctx = nullptr;
    for (;;) {
      const int rc = JS_ExecutePendingJob(rt, &job_ctx);
      if (rc == 0) break;
      if (rc < 0) throw extract_qjs_error(job_ctx ? job_ctx : ctx);
    }

    const JSPromiseStateEnum state = JS_PromiseState(ctx, result.get());
    if (state == JS_PROMISE_FULFILLED) {
      return QjsVal(ctx, JS_PromiseResult(ctx, result.get()));
    }
    if (state == JS_PROMISE_REJECTED) {
      QjsVal reason(ctx, JS_PromiseResult(ctx, result.get()));
      JS_Throw(ctx, reason.release());
      throw extract_qjs_error(ctx);
    }
    return result;
  }

  QjsVal eval_locked(std::string_view code, const EvalOptions& opts) {
    require_open_locked();
    JS_UpdateStackTop(rt);

    const uint32_t timeout = opts.timeoutMs.value_or(default_timeout_ms);
    DeadlineScope timer(*this, timeout);

    int flags = opts.module ? JS_EVAL_TYPE_MODULE : JS_EVAL_TYPE_GLOBAL;
    if (opts.strict) flags |= JS_EVAL_FLAG_STRICT;

    QjsVal res(ctx, JS_Eval(ctx, code.data(), code.size(), opts.filename.c_str(), flags));
    return finish_eval_locked(std::move(res));
  }

  std::optional<std::string> eval_json_locked(std::string_view code, const EvalOptions& opts) {
    QjsVal val = eval_locked(code, opts);
    if (JS_IsUndefined(val.get())) return std::nullopt;

    QjsVal json(ctx, JS_JSONStringify(ctx, val.get(), JS_UNDEFINED, JS_UNDEFINED));
    if (JS_IsException(json.get())) throw extract_qjs_error(ctx);
    if (JS_IsUndefined(json.get())) return std::nullopt;
    return qjs_to_string(ctx, json.get());
  }
};

JSValue host_fn_trampoline(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv, int magic,
                           JSValue*) {
  auto* eng = static_cast<Engine*>(JS_GetRuntimeOpaque(JS_GetRuntime(ctx)));
  if (!eng || !eng->active_bridge) {
    return JS_ThrowTypeError(ctx, "host functions can only be called during synchronous eval()");
  }
  return eng->active_bridge->invoke(ctx, magic, argc, argv);
}

/* JS-owned sandbox wrapper; destroyed exclusively on the JS thread. */
class Sandbox {
 public:
  explicit Sandbox(const SandboxOptions& opts = SandboxOptions{})
      : engine_(std::make_shared<Engine>(opts)) {}

  anybind::value eval(napi_env env, std::string_view code, const EvalOptions& opts) {
    std::lock_guard<std::mutex> lock(engine_->mutex);
    HostCallBridge bridge{env, host_fns_};
    BridgeGuard guard(*engine_, &bridge);
    QjsVal val = engine_->eval_locked(code, opts);
    return qjs_to_napi(env, engine_->ctx, val.get());
  }

  anybind::async_task<std::optional<std::string>> eval_json_async(std::string code,
                                                                  EvalOptions opts) {
    auto eng = engine_;
    return anybind::async("Sandbox::evalAsync",
                          [eng = std::move(eng), code = std::move(code), opts = std::move(opts)] {
                            std::lock_guard<std::mutex> lock(eng->mutex);
                            return eng->eval_json_locked(code, opts);
                          });
  }

  anybind::bytes compile(std::string_view code, const std::string& filename, bool is_module) {
    std::lock_guard<std::mutex> lock(engine_->mutex);
    engine_->require_open_locked();
    JS_UpdateStackTop(engine_->rt);

    const int flags =
        (is_module ? JS_EVAL_TYPE_MODULE : JS_EVAL_TYPE_GLOBAL) | JS_EVAL_FLAG_COMPILE_ONLY;
    QjsVal obj(engine_->ctx,
               JS_Eval(engine_->ctx, code.data(), code.size(), filename.c_str(), flags));
    if (JS_IsException(obj.get())) throw extract_qjs_error(engine_->ctx);

    size_t out_len = 0;
    uint8_t* buf = JS_WriteObject(engine_->ctx, &out_len, obj.get(), JS_WRITE_OBJ_BYTECODE);
    if (!buf) throw extract_qjs_error(engine_->ctx);

    anybind::bytes out(buf, out_len);
    js_free(engine_->ctx, buf);
    return out;
  }

  anybind::value eval_bytecode(napi_env env, anybind::bytes_view bytecode,
                               std::optional<uint32_t> timeout_ms) {
    std::lock_guard<std::mutex> lock(engine_->mutex);
    engine_->require_open_locked();
    JS_UpdateStackTop(engine_->rt);

    HostCallBridge bridge{env, host_fns_};
    BridgeGuard guard(*engine_, &bridge);
    Engine::DeadlineScope timer(*engine_, timeout_ms.value_or(engine_->default_timeout_ms));

    JSValue obj =
        JS_ReadObject(engine_->ctx, bytecode.data(), bytecode.size(), JS_READ_OBJ_BYTECODE);
    if (JS_IsException(obj)) throw extract_qjs_error(engine_->ctx);

    // JS_EvalFunction takes ownership of `obj`.
    QjsVal res(engine_->ctx, JS_EvalFunction(engine_->ctx, obj));
    QjsVal settled = engine_->finish_eval_locked(std::move(res));
    return qjs_to_napi(env, engine_->ctx, settled.get());
  }

  void set_global(napi_env env, const std::string& name, anybind::value val) {
    std::lock_guard<std::mutex> lock(engine_->mutex);
    engine_->require_open_locked();
    JS_UpdateStackTop(engine_->rt);

    QjsVal global(engine_->ctx, JS_GetGlobalObject(engine_->ctx));
    JSValue q_val = napi_to_qjs(env, engine_->ctx, val);
    if (JS_IsException(q_val)) throw extract_qjs_error(engine_->ctx);
    // JS_SetPropertyStr takes ownership of `q_val`.
    if (JS_SetPropertyStr(engine_->ctx, global.get(), name.c_str(), q_val) < 0) {
      throw extract_qjs_error(engine_->ctx);
    }
  }

  anybind::value get_global(napi_env env, const std::string& name) {
    std::lock_guard<std::mutex> lock(engine_->mutex);
    engine_->require_open_locked();
    JS_UpdateStackTop(engine_->rt);

    QjsVal global(engine_->ctx, JS_GetGlobalObject(engine_->ctx));
    QjsVal val(engine_->ctx, JS_GetPropertyStr(engine_->ctx, global.get(), name.c_str()));
    if (JS_IsException(val.get())) throw extract_qjs_error(engine_->ctx);
    return qjs_to_napi(env, engine_->ctx, val.get());
  }

  void define_function(const std::string& name, anybind::function fn) {
    std::lock_guard<std::mutex> lock(engine_->mutex);
    engine_->require_open_locked();
    JS_UpdateStackTop(engine_->rt);

    if (host_fns_.size() >= static_cast<size_t>(std::numeric_limits<int>::max())) {
      throw std::runtime_error("quickjs: too many host functions registered");
    }
    const int index = static_cast<int>(host_fns_.size());
    host_fns_.push_back(anybind::ref<anybind::function>::strong(fn));

    QjsVal global(engine_->ctx, JS_GetGlobalObject(engine_->ctx));
    JSValue q_fn = JS_NewCFunctionData(engine_->ctx, &host_fn_trampoline, 0, index, 0, nullptr);
    if (JS_IsException(q_fn)) {
      host_fns_.pop_back();
      throw extract_qjs_error(engine_->ctx);
    }
    if (JS_SetPropertyStr(engine_->ctx, global.get(), name.c_str(), q_fn) < 0) {
      host_fns_.pop_back();
      throw extract_qjs_error(engine_->ctx);
    }
  }

  void gc() {
    std::lock_guard<std::mutex> lock(engine_->mutex);
    engine_->require_open_locked();
    JS_RunGC(engine_->rt);
  }

  MemoryUsage memory_usage() {
    std::lock_guard<std::mutex> lock(engine_->mutex);
    engine_->require_open_locked();
    JSMemoryUsage u{};
    JS_ComputeMemoryUsage(engine_->rt, &u);
    std::optional<int64_t> limit;
    if (u.malloc_limit >= 0 && u.malloc_limit <= kMaxSafeInt) {
      limit = u.malloc_limit;
    }
    return MemoryUsage{u.malloc_size, limit, u.memory_used_size, u.obj_count, u.str_count};
  }

  void interrupt() noexcept { engine_->interrupt_requested.store(true, std::memory_order_relaxed); }

  void dispose() {
    engine_->interrupt_requested.store(true, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(engine_->mutex);
    host_fns_.clear();
    engine_->close_locked();
  }

  bool disposed() const {
    std::lock_guard<std::mutex> lock(engine_->mutex);
    return engine_->rt == nullptr;
  }

 private:
  struct BridgeGuard {
    Engine& eng;
    BridgeGuard(Engine& e, HostCallBridge* b) noexcept : eng(e) { eng.active_bridge = b; }
    ~BridgeGuard() { eng.active_bridge = nullptr; }
  };

  std::shared_ptr<Engine> engine_;
  std::vector<anybind::ref<anybind::function>> host_fns_;
};

}  // namespace

ANYBIND_MODULE(quickjs, m) {
  using namespace anybind::literals;
  using anybind::doc;
  napi_env env = m.env();

  anybind::class_<Sandbox>(m, "Sandbox",
                           doc("An isolated QuickJS-NG runtime and execution context."),
                           anybind::init<SandboxOptions>{}, "options"_a = SandboxOptions{})
      .def(
          "eval",
          [env](Sandbox& sb, std::string_view code, const EvalOptions& opts) {
            return sb.eval(env, code, opts);
          },
          doc("Evaluates JavaScript code synchronously and converts the result to a host value."),
          "code"_a, "options"_a = EvalOptions{})
      .def("evalJsonAsync", &Sandbox::eval_json_async,
           doc("Evaluates code on the thread pool and returns the JSON-encoded result."), "code"_a,
           "options"_a = EvalOptions{})
      .def("compile", &Sandbox::compile, doc("Compiles JavaScript source into QuickJS bytecode."),
           "code"_a, "filename"_a = std::string("<compile>"), "module"_a = false)
      .def(
          "evalBytecode",
          [env](Sandbox& sb, anybind::bytes_view bytecode, std::optional<uint32_t> timeout_ms) {
            return sb.eval_bytecode(env, bytecode, timeout_ms);
          },
          doc("Executes precompiled QuickJS bytecode from a zero-copy buffer view."), "bytecode"_a,
          "timeoutMs"_a = std::nullopt)
      .def(
          "setGlobal",
          [env](Sandbox& sb, const std::string& name, anybind::value val) {
            sb.set_global(env, name, val);
          },
          doc("Sets a global property inside the sandbox."), "name"_a, "value"_a)
      .def(
          "getGlobal",
          [env](Sandbox& sb, const std::string& name) { return sb.get_global(env, name); },
          doc("Reads a global property from the sandbox."), "name"_a)
      .def("defineFunction", &Sandbox::define_function,
           doc("Exposes a synchronous host JS function on the sandbox global object."), "name"_a,
           "fn"_a)
      .def("gc", &Sandbox::gc, doc("Runs QuickJS garbage collection immediately."))
      .def("memoryUsage", &Sandbox::memory_usage,
           doc("Returns current memory statistics for the QuickJS runtime."))
      .def("interrupt", &Sandbox::interrupt,
           doc("Signals the interrupt handler to abort currently executing code."))
      .def("dispose", &Sandbox::dispose,
           doc("Releases the QuickJS runtime and all registered host function references."))
      .def_property_readonly("disposed", &Sandbox::disposed);

  m.def(
      "evalCode",
      [env](std::string_view code, const SandboxOptions& sb_opts, const EvalOptions& eval_opts) {
        Sandbox sb(sb_opts);
        return sb.eval(env, code, eval_opts);
      },
      doc("Evaluates code in a fresh one-shot sandbox."), "code"_a,
      "sandboxOptions"_a = SandboxOptions{}, "evalOptions"_a = EvalOptions{});

  m.def(
      "evalCodeJsonAsync",
      [](std::string code, SandboxOptions sb_opts, EvalOptions eval_opts) {
        return anybind::async("evalCodeAsync",
                              [code = std::move(code), sb_opts, eval_opts = std::move(eval_opts)] {
                                Engine eng(sb_opts);
                                return eng.eval_json_locked(code, eval_opts);
                              });
      },
      doc("Evaluates code in a fresh one-shot sandbox on the thread pool (JSON result)."), "code"_a,
      "sandboxOptions"_a = SandboxOptions{}, "evalOptions"_a = EvalOptions{});
}
