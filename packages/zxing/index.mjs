import { createRequire } from "node:module";

const require = createRequire(import.meta.url);
export const {
  ImageFormat,
  Binarizer,
  TextMode,
  readBarcodes,
  readBarcodesAsync,
  writeBarcode,
  writeBarcodeAsync,
  supportedFormats,
} = require("./index.js");
