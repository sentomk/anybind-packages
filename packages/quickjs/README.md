# @anybind/quickjs

Sandboxed [QuickJS-NG](https://github.com/quickjs-ng/quickjs) engine for Node.js, Bun,
Deno, and Electron, powered by [anybind](https://github.com/sentomk/anybind).

## Install

```sh
npm install @anybind/quickjs
```

## Usage

```js
import { Sandbox, evalCode, evalCodeAsync } from "@anybind/quickjs";

// One-shot evaluation in a fresh sandbox.
const sum = evalCode("1 + 2 * 3", {
  memoryLimit: 8 * 1024 * 1024,
  timeoutMs: 100,
});

// Persistent sandbox with globals, host callbacks, bytecode, and thread-pool async eval.
const sb = new Sandbox({ memoryLimit: 16 * 1024 * 1024, timeoutMs: 500 });
sb.setGlobal("cfg", { retries: 3 });
sb.defineFunction("add", (a, b) => a + b);

const value = sb.eval("add(10, cfg.retries)");
const asyncValue = await sb.evalAsync("Promise.resolve({ ok: true })");

const bytecode = sb.compile("add(20, 22)");
const fromBytecode = sb.evalBytecode(bytecode);

sb.dispose();
```

## License

[MIT](LICENSE)
