"use strict";

const { existsSync } = require("node:fs");
const { join } = require("node:path");

function platformPkgName() {
  const { platform, arch } = process;
  if (platform === "darwin") return `@anybind/zxing-darwin-${arch}`;
  if (platform === "win32") return `@anybind/zxing-win32-${arch}-msvc`;
  if (platform === "linux") {
    const isMusl =
      typeof process.report?.getReport === "function" &&
      !process.report.getReport()?.header?.glibcVersionRuntime;
    return `@anybind/zxing-linux-${arch}-${isMusl ? "musl" : "gnu"}`;
  }
  throw new Error(`@anybind/zxing: unsupported platform ${platform}-${arch}`);
}

function loadBinding() {
  const local = join(__dirname, "build", "zxing.node");
  if (existsSync(local)) return require(local);
  return require(platformPkgName());
}

const native = loadBinding();
const {
  ImageFormat,
  Binarizer,
  TextMode,
  readBarcodes,
  readBarcodesAsync,
  writeBarcode,
  writeBarcodeAsync,
  supportedFormats,
} = native;

module.exports = {
  ImageFormat,
  Binarizer,
  TextMode,
  readBarcodes,
  readBarcodesAsync,
  writeBarcode,
  writeBarcodeAsync,
  supportedFormats,
};
