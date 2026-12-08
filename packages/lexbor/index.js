"use strict";

const { existsSync } = require("node:fs");
const { join } = require("node:path");

function platformPkgName() {
  const { platform, arch } = process;
  if (platform === "darwin") return `@anybind/lexbor-darwin-${arch}`;
  if (platform === "win32") return `@anybind/lexbor-win32-${arch}-msvc`;
  if (platform === "linux") {
    const isMusl =
      typeof process.report?.getReport === "function" &&
      !process.report.getReport()?.header?.glibcVersionRuntime;
    return `@anybind/lexbor-linux-${arch}-${isMusl ? "musl" : "gnu"}`;
  }
  throw new Error(`@anybind/lexbor: unsupported platform ${platform}-${arch}`);
}

function loadBinding() {
  const local = join(__dirname, "build", "lexbor.node");
  if (existsSync(local)) return require(local);
  return require(platformPkgName());
}

const native = loadBinding();
const { Document, Element, parse, parseAsync } = native;

module.exports = {
  Document,
  Element,
  parse,
  parseAsync,
};
