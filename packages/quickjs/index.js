"use strict";

const { existsSync } = require("node:fs");
const { join } = require("node:path");

function platformPkgName() {
  const { platform, arch } = process;
  if (platform === "darwin") return `@anybind/quickjs-darwin-${arch}`;
  if (platform === "win32") return `@anybind/quickjs-win32-${arch}-msvc`;
  if (platform === "linux") {
    const isMusl =
      typeof process.report?.getReport === "function" &&
      !process.report.getReport()?.header?.glibcVersionRuntime;
    return `@anybind/quickjs-linux-${arch}-${isMusl ? "musl" : "gnu"}`;
  }
  throw new Error(`@anybind/quickjs: unsupported platform ${platform}-${arch}`);
}

function loadBinding() {
  const local = join(__dirname, "build", "quickjs.node");
  if (existsSync(local)) return require(local);
  return require(platformPkgName());
}

const native = loadBinding();

native.Sandbox.prototype.evalAsync = async function evalAsync(code, options) {
  const json = await this.evalJsonAsync(code, options);
  return json === undefined ? undefined : JSON.parse(json);
};

async function evalCodeAsync(code, sandboxOptions, evalOptions) {
  const json = await native.evalCodeJsonAsync(
    code,
    sandboxOptions,
    evalOptions,
  );
  return json === undefined ? undefined : JSON.parse(json);
}

const { Sandbox, evalCode } = native;

module.exports = {
  Sandbox,
  evalCode,
  evalCodeAsync,
};
