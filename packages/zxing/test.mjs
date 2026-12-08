import assert from "node:assert/strict";
import {
  Binarizer,
  ImageFormat,
  readBarcodes,
  readBarcodesAsync,
  supportedFormats,
  TextMode,
  writeBarcode,
  writeBarcodeAsync,
} from "./index.mjs";

// Supported format introspection covers readable and creatable symbologies.
const readable = supportedFormats("AllReadable");
const creatable = supportedFormats("AllCreatable");
assert.ok(readable.includes("QRCode"));
assert.ok(readable.includes("Code128"));
assert.ok(creatable.includes("QRCode"));

// Generate a QR code and round-trip it from the grayscale pixel buffer.
const payload = "https://github.com/sentomk/anybind";
const qr = writeBarcode(payload, {
  format: "QRCode",
  options: "ecLevel=M",
  scale: 6,
});
assert.equal(qr.format, "QRCode");
assert.ok(qr.width > 0 && qr.height > 0);
assert.equal(qr.data.byteLength, qr.width * qr.height);
assert.ok(qr.svg.includes("<svg"));
assert.ok(qr.utf8.length > 0);

const decoded = readBarcodes(qr.data, qr.width, qr.height, ImageFormat.Lum, {
  formats: ["QRCode"],
  binarizer: Binarizer.LocalAverage,
  textMode: TextMode.HRI,
});
assert.equal(decoded.length, 1);
assert.equal(decoded[0].isValid, true);
assert.equal(decoded[0].format, "QRCode");
assert.equal(decoded[0].text, payload);
assert.equal(decoded[0].contentType, "Text");
assert.equal(decoded[0].rotation, 0);
assert.ok(decoded[0].position.bottomRight.x > decoded[0].position.topLeft.x);

// Expand grayscale pixels to RGBA and verify zero-copy RGBA decoding.
const rgba = new Uint8Array(qr.width * qr.height * 4);
for (let i = 0; i < qr.data.length; i++) {
  const v = qr.data[i];
  rgba[i * 4] = v;
  rgba[i * 4 + 1] = v;
  rgba[i * 4 + 2] = v;
  rgba[i * 4 + 3] = 255;
}
const fromRgba = readBarcodes(rgba, qr.width, qr.height, ImageFormat.RGBA);
assert.equal(fromRgba.length, 1);
assert.equal(fromRgba[0].text, payload);

// Linear 1D barcode round-trip (Code128).
const code128 = writeBarcode("ANYBIND-2026", { format: "Code128", scale: 3 });
const linear = readBarcodes(
  code128.data,
  code128.width,
  code128.height,
  ImageFormat.Lum,
  { formats: ["Code128"] },
);
assert.equal(linear.length, 1);
assert.equal(linear[0].format, "Code128");
assert.equal(linear[0].text, "ANYBIND-2026");

// Binary payload round-trip via Uint8Array overload.
const rawBytes = new Uint8Array([0x00, 0x01, 0x7f, 0x80, 0xfe, 0xff]);
const binQr = writeBarcode(rawBytes, { format: "QRCode", scale: 6 });
const binDecoded = readBarcodes(
  binQr.data,
  binQr.width,
  binQr.height,
  ImageFormat.Lum,
);
assert.equal(binDecoded.length, 1);
assert.deepEqual(binDecoded[0].bytes, rawBytes);

// Thread-pool async encoding and decoding.
const asyncQr = await writeBarcodeAsync("async-zxing", {
  format: "DataMatrix",
  scale: 6,
});
const asyncDecoded = await readBarcodesAsync(
  asyncQr.data,
  asyncQr.width,
  asyncQr.height,
  ImageFormat.Lum,
  { formats: ["DataMatrix"] },
);
assert.equal(asyncDecoded.length, 1);
assert.equal(asyncDecoded[0].format, "DataMatrix");
assert.equal(asyncDecoded[0].text, "async-zxing");

// Invalid buffer bounds raise an Error rather than reading out of bounds.
assert.throws(
  () => readBarcodes(new Uint8Array(4), 100, 100, ImageFormat.Lum),
  /out of bounds|inconsistent/i,
);

console.log("all zxing tests passed");
