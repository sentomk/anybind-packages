# @anybind/zxing

Fast native C++ barcode and QR code reader and generator built on
[zxing-cpp](https://github.com/zxing-cpp/zxing-cpp) for Node.js, Bun, Deno, and Electron,
powered by [anybind](https://github.com/sentomk/anybind).

## Install

```sh
npm install @anybind/zxing
```

## Usage

```js
import {
  ImageFormat,
  readBarcodes,
  readBarcodesAsync,
  writeBarcode,
} from "@anybind/zxing";

// Generate a QR code (returns grayscale bitmap, SVG, and terminal UTF-8 art).
const qr = writeBarcode("https://github.com/sentomk/anybind", {
  format: "QRCode",
  options: "ecLevel=M",
  scale: 6,
});

// Decode directly from a zero-copy raw pixel buffer (e.g. from sharp or Canvas ImageData).
const results = readBarcodes(qr.data, qr.width, qr.height, ImageFormat.Lum, {
  formats: ["QRCode"],
});
console.log(results[0].text, results[0].format, results[0].position);

// Decode off the event loop on the Node-API thread pool.
const asyncResults = await readBarcodesAsync(
  qr.data,
  qr.width,
  qr.height,
  ImageFormat.Lum,
);
```

## License

[MIT](LICENSE)
