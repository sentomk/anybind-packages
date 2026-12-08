/*
 * anybind binding for zxing-cpp v3 (barcode & QR code reader and writer).
 * SPDX-License-Identifier: MIT
 */
#include <Barcode.h>
#include <BarcodeFormat.h>
#include <CreateBarcode.h>
#include <ImageView.h>
#include <ReadBarcode.h>
#include <ReaderOptions.h>
#include <WriteBarcode.h>
#include <anybind/anybind.h>
#include <stddef.h>
#include <stdint.h>

#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/* Plain structs exported as JavaScript option bags and result objects. */

struct Point {
  int x;
  int y;
};
ANYBIND_STRUCT(Point, x, y);

struct Position {
  Point topLeft;
  Point topRight;
  Point bottomRight;
  Point bottomLeft;
};
ANYBIND_STRUCT(Position, topLeft, topRight, bottomRight, bottomLeft);

struct ReadOptions {
  std::vector<std::string> formats = {};
  bool tryHarder = true;
  bool tryRotate = true;
  bool tryInvert = true;
  bool tryDownscale = true;
  bool tryDenoise = false;
  bool isPure = false;
  uint8_t maxNumberOfSymbols = 255;
  bool returnErrors = false;
  ZXing::Binarizer binarizer = ZXing::Binarizer::LocalAverage;
  ZXing::TextMode textMode = ZXing::TextMode::HRI;
};
ANYBIND_STRUCT_DEFAULTS(ReadOptions, formats, tryHarder, tryRotate, tryInvert, tryDownscale,
                        tryDenoise, isPure, maxNumberOfSymbols, returnErrors, binarizer, textMode);

struct BarcodeResult {
  bool isValid;
  std::string format;
  std::string text;
  anybind::bytes bytes;
  std::string contentType;
  Position position;
  int rotation;
  bool isMirrored;
  bool isInverted;
  std::string symbologyIdentifier;
  std::optional<std::string> error;
};
ANYBIND_STRUCT(BarcodeResult, isValid, format, text, bytes, contentType, position, rotation,
               isMirrored, isInverted, symbologyIdentifier, error);

struct WriteOptions {
  std::string format = "QRCode";
  std::string options = {};
  int scale = 4;
  int rotate = 0;
  bool invert = false;
  bool addHRT = false;
  bool addQuietZones = true;
};
ANYBIND_STRUCT_DEFAULTS(WriteOptions, format, options, scale, rotate, invert, addHRT,
                        addQuietZones);

struct WriteResult {
  std::string format;
  int width;
  int height;
  anybind::bytes data;
  std::string svg;
  std::string utf8;
};
ANYBIND_STRUCT(WriteResult, format, width, height, data, svg, utf8);

namespace {

ZXing::ReaderOptions to_zxing_reader_options(const ReadOptions& opts) {
  ZXing::ReaderOptions out;
  if (!opts.formats.empty()) {
    std::vector<ZXing::BarcodeFormat> parsed;
    parsed.reserve(opts.formats.size());
    for (const std::string& name : opts.formats) {
      parsed.push_back(ZXing::BarcodeFormatFromString(name));
    }
    out.setFormats(ZXing::BarcodeFormats(std::move(parsed)));
  }
  out.setTryHarder(opts.tryHarder);
  out.setTryRotate(opts.tryRotate);
  out.setTryInvert(opts.tryInvert);
  out.setTryDownscale(opts.tryDownscale);
  out.setTryDenoise(opts.tryDenoise);
  out.setIsPure(opts.isPure);
  out.setMaxNumberOfSymbols(opts.maxNumberOfSymbols);
  out.setReturnErrors(opts.returnErrors);
  out.setBinarizer(opts.binarizer);
  out.setTextMode(opts.textMode);
  return out;
}

ZXing::WriterOptions to_zxing_writer_options(const WriteOptions& opts) {
  ZXing::WriterOptions out;
  out.scale(opts.scale);
  out.rotate(opts.rotate);
  out.invert(opts.invert);
  out.addHRT(opts.addHRT);
  out.addQuietZones(opts.addQuietZones);
  return out;
}

BarcodeResult to_barcode_result(const ZXing::Barcode& b) {
  const ZXing::Position& pos = b.position();
  std::optional<std::string> err;
  if (b.error()) {
    err = ZXing::ToString(b.error());
  }
  const auto& raw = b.bytes();
  return BarcodeResult{
      b.isValid(),
      std::string(ZXing::EnumName(b.format())),
      b.text(),
      anybind::bytes(raw.data(), raw.size()),
      ZXing::ToString(b.contentType()),
      Position{
          Point{pos.topLeft().x, pos.topLeft().y},
          Point{pos.topRight().x, pos.topRight().y},
          Point{pos.bottomRight().x, pos.bottomRight().y},
          Point{pos.bottomLeft().x, pos.bottomLeft().y},
      },
      b.rotation(),
      b.isMirrored(),
      b.isInverted(),
      b.symbologyIdentifier(),
      std::move(err),
  };
}

std::vector<BarcodeResult> read_barcodes_impl(const uint8_t* data, size_t size, int width,
                                              int height, ZXing::ImageFormat format,
                                              const ReadOptions& opts) {
  if (size > static_cast<size_t>(std::numeric_limits<int>::max())) {
    throw std::invalid_argument("zxing: image buffer exceeds maximum supported size");
  }
  const ZXing::ImageView view(data, static_cast<int>(size), width, height, format);
  const ZXing::ReaderOptions reader_opts = to_zxing_reader_options(opts);
  const ZXing::Barcodes barcodes = ZXing::ReadBarcodes(view, reader_opts);
  std::vector<BarcodeResult> out;
  out.reserve(barcodes.size());
  for (const ZXing::Barcode& b : barcodes) {
    out.push_back(to_barcode_result(b));
  }
  return out;
}

WriteResult render_barcode(const ZXing::Barcode& barcode, const WriteOptions& opts) {
  const ZXing::WriterOptions writer_opts = to_zxing_writer_options(opts);
  const ZXing::Image img = ZXing::WriteBarcodeToImage(barcode, writer_opts);
  const size_t byte_len = static_cast<size_t>(img.width()) * static_cast<size_t>(img.height()) *
                          static_cast<size_t>(img.pixStride());
  return WriteResult{
      std::string(ZXing::EnumName(barcode.format())),
      img.width(),
      img.height(),
      anybind::bytes(img.data(), byte_len),
      ZXing::WriteBarcodeToSVG(barcode, writer_opts),
      ZXing::WriteBarcodeToUtf8(barcode, writer_opts),
  };
}

WriteResult write_barcode_text(std::string_view content, const WriteOptions& opts) {
  const ZXing::BarcodeFormat fmt = ZXing::BarcodeFormatFromString(opts.format);
  const ZXing::CreatorOptions creator_opts(fmt, opts.options);
  const ZXing::Barcode barcode = ZXing::CreateBarcodeFromText(content, creator_opts);
  return render_barcode(barcode, opts);
}

WriteResult write_barcode_bytes(const uint8_t* data, size_t size, const WriteOptions& opts) {
  if (size > static_cast<size_t>(std::numeric_limits<int>::max())) {
    throw std::invalid_argument("zxing: payload exceeds maximum supported size");
  }
  const ZXing::BarcodeFormat fmt = ZXing::BarcodeFormatFromString(opts.format);
  const ZXing::CreatorOptions creator_opts(fmt, opts.options);
  const ZXing::Barcode barcode =
      ZXing::CreateBarcodeFromBytes(data, static_cast<int>(size), creator_opts);
  return render_barcode(barcode, opts);
}

std::vector<std::string> list_supported_formats(std::string_view filter) {
  const ZXing::BarcodeFormats filter_formats =
      filter.empty() ? ZXing::BarcodeFormats{} : ZXing::BarcodeFormatsFromString(filter);
  const ZXing::BarcodeFormats formats = ZXing::BarcodeFormats::list(filter_formats);
  std::vector<std::string> out;
  out.reserve(static_cast<size_t>(formats.size()));
  for (ZXing::BarcodeFormat f : formats) {
    out.emplace_back(ZXing::EnumName(f));
  }
  return out;
}

}  // namespace

ANYBIND_MODULE(zxing, m) {
  using namespace anybind::literals;
  using anybind::doc;

  anybind::enum_<ZXing::ImageFormat>(m, "ImageFormat")
      .value("Lum", ZXing::ImageFormat::Lum)
      .value("LumA", ZXing::ImageFormat::LumA)
      .value("RGB", ZXing::ImageFormat::RGB)
      .value("BGR", ZXing::ImageFormat::BGR)
      .value("RGBA", ZXing::ImageFormat::RGBA)
      .value("ARGB", ZXing::ImageFormat::ARGB)
      .value("BGRA", ZXing::ImageFormat::BGRA)
      .value("ABGR", ZXing::ImageFormat::ABGR);

  anybind::enum_<ZXing::Binarizer>(m, "Binarizer")
      .value("LocalAverage", ZXing::Binarizer::LocalAverage)
      .value("GlobalHistogram", ZXing::Binarizer::GlobalHistogram)
      .value("FixedThreshold", ZXing::Binarizer::FixedThreshold)
      .value("BoolCast", ZXing::Binarizer::BoolCast);

  anybind::enum_<ZXing::TextMode>(m, "TextMode")
      .value("Plain", ZXing::TextMode::Plain)
      .value("ECI", ZXing::TextMode::ECI)
      .value("HRI", ZXing::TextMode::HRI)
      .value("Escaped", ZXing::TextMode::Escaped)
      .value("Hex", ZXing::TextMode::Hex)
      .value("HexECI", ZXing::TextMode::HexECI);

  m.def(
      "readBarcodes",
      [](anybind::bytes_view pixels, int width, int height, ZXing::ImageFormat format,
         const ReadOptions& opts) {
        return read_barcodes_impl(pixels.data(), pixels.size(), width, height, format, opts);
      },
      doc("Decodes barcodes from a zero-copy raw pixel buffer."), "pixels"_a, "width"_a, "height"_a,
      "format"_a = ZXing::ImageFormat::Lum, "options"_a = ReadOptions{});

  m.def(
      "readBarcodesAsync",
      [](anybind::bytes pixels, int width, int height, ZXing::ImageFormat format,
         ReadOptions opts) {
        return anybind::async("zxing::readBarcodesAsync", [pixels = std::move(pixels), width,
                                                           height, format, opts = std::move(opts)] {
          return read_barcodes_impl(pixels.data(), pixels.size(), width, height, format, opts);
        });
      },
      doc("Decodes barcodes from a raw pixel buffer on the thread pool."), "pixels"_a, "width"_a,
      "height"_a, "format"_a = ZXing::ImageFormat::Lum, "options"_a = ReadOptions{});

  m.def(
      "writeBarcode",
      [](std::string_view content, const WriteOptions& opts) {
        return write_barcode_text(content, opts);
      },
      doc("Generates a barcode or QR code from UTF-8 text."), "content"_a,
      "options"_a = WriteOptions{});

  m.def(
      "writeBarcode",
      [](anybind::bytes_view content, const WriteOptions& opts) {
        return write_barcode_bytes(content.data(), content.size(), opts);
      },
      doc("Generates a barcode or QR code from raw binary bytes."), "content"_a,
      "options"_a = WriteOptions{});

  m.def(
      "writeBarcodeAsync",
      [](std::string content, WriteOptions opts) {
        return anybind::async("zxing::writeBarcodeAsync",
                              [content = std::move(content), opts = std::move(opts)] {
                                return write_barcode_text(content, opts);
                              });
      },
      doc("Generates a barcode or QR code from UTF-8 text on the thread pool."), "content"_a,
      "options"_a = WriteOptions{});

  m.def(
      "writeBarcodeAsync",
      [](anybind::bytes content, WriteOptions opts) {
        return anybind::async("zxing::writeBarcodeAsync",
                              [content = std::move(content), opts = std::move(opts)] {
                                return write_barcode_bytes(content.data(), content.size(), opts);
                              });
      },
      doc("Generates a barcode or QR code from raw binary bytes on the thread pool."), "content"_a,
      "options"_a = WriteOptions{});

  m.def("supportedFormats", &list_supported_formats,
        doc("Lists supported barcode format names, optionally filtered (e.g. 'AllReadable', "
            "'AllCreatable', 'AllLinear', 'AllMatrix')."),
        "filter"_a = std::string_view{});
}
