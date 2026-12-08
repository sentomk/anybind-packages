import assert from "node:assert/strict";
import { evalCode, evalCodeAsync, Sandbox } from "./index.mjs";

// One-shot evaluation round-trips primitives, plain objects, arrays and Uint8Array.
assert.equal(evalCode("1 + 2 * 3"), 7);
assert.deepEqual(evalCode("({ ok: true, list: [1, 'two', null] })"), {
  ok: true,
  list: [1, "two", null],
});
assert.deepEqual(
  evalCode("new Uint8Array([1, 2, 3])"),
  new Uint8Array([1, 2, 3]),
);

// Stateful sandbox with injected globals and synchronous host callbacks.
const sb = new Sandbox({ memoryLimit: 8 * 1024 * 1024, timeoutMs: 200 });
sb.setGlobal("cfg", { factor: 10, bytes: new Uint8Array([4, 5]) });
sb.defineFunction("add", (a, b) => a + b);
sb.defineFunction("boom", () => {
  throw new Error("from host");
});

assert.equal(sb.eval("add(cfg.factor, cfg.bytes[1])"), 15);
assert.equal(sb.eval("try { boom(); } catch (e) { e.message; }"), "from host");

// Pending microtasks are drained and settled Promises are unwrapped.
assert.equal(sb.eval("Promise.resolve(42).then((x) => x * 2)"), 84);

// Precompiled bytecode runs directly from a zero-copy buffer view.
const bc = sb.compile("add(20, 22)");
assert.ok(bc instanceof Uint8Array && bc.byteLength > 0);
assert.equal(sb.evalBytecode(bc), 42);

// Execution exceeding timeoutMs is aborted by the interrupt handler.
assert.throws(
  () => sb.eval("while (true) {}", { timeoutMs: 50 }),
  /interrupted/i,
);

// Thread-pool evaluation runs off the host event loop.
const asyncVal = await sb.evalAsync(
  "let s = 0; for (let i = 1; i <= 1000; i++) s += i; ({ s })",
);
assert.deepEqual(asyncVal, { s: 500500 });

const oneShotAsync = await evalCodeAsync("Promise.resolve([1, 2, 3])");
assert.deepEqual(oneShotAsync, [1, 2, 3]);

// Memory usage reporting and explicit disposal.
const mem = sb.memoryUsage();
assert.ok(mem.mallocSize > 0);
sb.dispose();
assert.equal(sb.disposed, true);
assert.throws(() => sb.eval("1"), /disposed/i);

console.log("all quickjs tests passed");
