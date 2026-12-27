/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/formats/image/png.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "common/formats/compress/zlib.h"
#include "common/formats/image/exif.h"

namespace image {
namespace {

const uint8_t Signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
const size_t MaxIccSize = 16u << 20;

// The pixels of a pass of Adam7 start at (x, y) and are (dx, dy) apart.
struct Pass {
  uint32_t x, y, dx, dy;
};

const Pass Adam7[7] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4},
                       {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};
const Pass WholeImage = {0, 0, 1, 1};

struct Decoder {
  PngImage &image;
  std::string &error;
  util::Bytes palette; // RGB
  util::Bytes transparency;
  bool hasTransparency = false;
  util::Bytes compressed;
  // The bytes that all IDAT chunks together may have.
  uint64_t compressedLimit = 0;

  Decoder(PngImage &image, std::string &error) : image(image), error(error) {}

  bool fail(const std::string &text) {
    error = text;
    return false;
  }

  unsigned getFileChannels() const {
    switch (image.colorType) {
    case PNG_RGB:
      return 3;
    case PNG_GRAY_ALPHA:
      return 2;
    case PNG_RGBA:
      return 4;
    default:
      return 1;
    }
  }

  bool readHeader(const uint8_t *data, size_t size);
  bool readPalette(const uint8_t *data, size_t size);
  bool readTransparency(const uint8_t *data, size_t size);
  bool readIcc(const uint8_t *data, size_t size);
  bool readExif(const uint8_t *data, size_t size);
  void getRawSize(uint64_t &size, uint64_t &rows) const;
  bool decodePixels();
  bool decodePass(const Pass &pass, const uint8_t *&raw, util::Bytes &previous);
  bool storeRow(const Pass &pass, uint32_t y, uint32_t count,
                const uint8_t *row);
};

bool Decoder::readHeader(const uint8_t *data, size_t size) {
  if (size != 13)
    return fail("IHDR has " + std::to_string(size) + " bytes, not 13");

  image.width = util::readBE32(data);
  image.height = util::readBE32(data + 4);
  image.depth = data[8];
  const unsigned type = data[9];

  if (data[10] != 0)
    return fail("unknown compression method " + std::to_string(data[10]));
  if (data[11] != 0)
    return fail("unknown filter method " + std::to_string(data[11]));
  if (data[12] > 1)
    return fail("unknown interlace method " + std::to_string(data[12]));

  image.interlaced = data[12] == 1;
  const unsigned depth = image.depth;
  bool valid = false;

  switch (type) {
  case PNG_GRAY:
    valid = depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16;
    break;
  case PNG_PALETTE:
    valid = depth == 1 || depth == 2 || depth == 4 || depth == 8;
    break;
  case PNG_RGB:
  case PNG_GRAY_ALPHA:
  case PNG_RGBA:
    valid = depth == 8 || depth == 16;
    break;
  default:
    return fail("unknown color type " + std::to_string(type));
  }

  if (!valid)
    return fail("color type " + std::to_string(type) + " cannot have depth " +
                std::to_string(depth));

  image.colorType = static_cast<PngColorType>(type);
  const unsigned channels =
      type == PNG_GRAY || type == PNG_GRAY_ALPHA ? 2 : 4;

  if (!isImageSizeAllowed(image.width, image.height, channels, depth == 16))
    return fail("image of " + std::to_string(image.width) + "x" +
                std::to_string(image.height) + " pixels is empty or too large");

  if (image.cgbi &&
      (depth != 8 || image.interlaced ||
       (type != PNG_RGB && type != PNG_RGBA)))
    return fail("unsupported CgBI image (Apple's iOS variant of PNG) with "
                "color type " + std::to_string(type) + " and depth " +
                std::to_string(depth));

  // Deflate expands data that does not compress by little: 5 bytes for each
  // stored block and 1 bit for each byte with the fixed codes. The margin for
  // each row allows an encoder that flushes after every row.
  uint64_t rawSize = 0, rows = 0;
  getRawSize(rawSize, rows);
  compressedLimit = rawSize + rawSize / 4 + rows * 16 + 65536;
  return true;
}

bool Decoder::readPalette(const uint8_t *data, size_t size) {
  if (image.colorType == PNG_GRAY || image.colorType == PNG_GRAY_ALPHA)
    return fail("PLTE in a gray image");
  if (size == 0 || size % 3 != 0 || size > 768 ||
      (image.colorType == PNG_PALETTE && size / 3 > (1u << image.depth)))
    return fail("PLTE has " + std::to_string(size) + " bytes");

  palette.assign(data, data + size);
  return true;
}

bool Decoder::readTransparency(const uint8_t *data, size_t size) {
  bool valid = false;

  switch (image.colorType) {
  case PNG_GRAY:
    valid = size == 2;
    break;
  case PNG_RGB:
    valid = size == 6;
    break;
  case PNG_PALETTE:
    if (palette.empty())
      return fail("tRNS before PLTE");
    valid = size >= 1 && size <= palette.size() / 3;
    break;
  default:
    return fail("tRNS in an image with alpha");
  }

  if (!valid)
    return fail("tRNS has " + std::to_string(size) + " bytes");

  if (image.colorType != PNG_PALETTE)
    for (size_t i = 0; i < size; i += 2)
      if (util::readBE16(data + i) >= (1u << image.depth))
        return fail("tRNS value is out of range");

  transparency.assign(data, data + size);
  hasTransparency = true;
  return true;
}

bool Decoder::readIcc(const uint8_t *data, size_t size) {
  // A name of 1 to 79 bytes, a zero and the compression method.
  const uint8_t *end =
      static_cast<const uint8_t *>(std::memchr(data, 0, std::min<size_t>(size,
                                                                         80)));

  if (!end || end == data || size - (end - data) < 2 || end[1] != 0)
    return fail("invalid iCCP chunk");

  const uint8_t *stream = end + 2;
  const size_t streamSize = data + size - stream;
  size_t capacity = streamSize < MaxIccSize / 4 ? streamSize * 4 + 4096
                                                 : MaxIccSize;

  for (;;) {
    util::Bytes profile(capacity);
    size_t produced = 0, used = 0;
    std::string reason;
    const compress::ZlibResult result =
        compress::decodeZlib(stream, streamSize, profile.data(), capacity,
                             produced, reason, &used);

    if (result == compress::ZLIB_TOO_LARGE && capacity < MaxIccSize) {
      capacity = std::min(MaxIccSize, capacity * 4);
      continue;
    }

    if (result != compress::ZLIB_OK)
      return fail("iCCP: " + reason);
    if (used != streamSize)
      return fail("iCCP has bytes after the compressed data");
    if (produced == 0)
      return fail("iCCP has an empty profile");

    profile.resize(produced);
    image.color.icc.swap(profile);
    return true;
  }
}

bool Decoder::readExif(const uint8_t *data, size_t size) {
  uint16_t orientation = 1;

  if (!readExifOrientation(data, size, orientation))
    return fail("invalid eXIf chunk");
  if (orientation != 1)
    return fail("unsupported eXIf orientation " + std::to_string(orientation));

  return true;
}

uint8_t paeth(int a, int b, int c) {
  const int p = a + b - c;
  const int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
  return static_cast<uint8_t>(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}

// Reverses the filter of one row in place. 'previous' is the row above and has
// the same size.
bool unfilter(uint8_t type, uint8_t *row, const uint8_t *previous, size_t size,
              size_t step) {
  switch (type) {
  case 0:
    break;
  case 1:
    for (size_t i = step; i < size; ++i)
      row[i] = static_cast<uint8_t>(row[i] + row[i - step]);
    break;
  case 2:
    for (size_t i = 0; i < size; ++i)
      row[i] = static_cast<uint8_t>(row[i] + previous[i]);
    break;
  case 3:
    for (size_t i = 0; i < size; ++i) {
      const unsigned left = i < step ? 0 : row[i - step];
      row[i] = static_cast<uint8_t>(row[i] + (left + previous[i]) / 2);
    }
    break;
  case 4:
    for (size_t i = 0; i < size; ++i) {
      const int left = i < step ? 0 : row[i - step];
      const int corner = i < step ? 0 : previous[i - step];
      row[i] =
          static_cast<uint8_t>(row[i] + paeth(left, previous[i], corner));
    }
    break;
  default:
    return false;
  }

  return true;
}

uint32_t passSize(uint32_t total, uint32_t start, uint32_t step) {
  return total > start ? (total - start + step - 1) / step : 0;
}

bool Decoder::storeRow(const Pass &pass, uint32_t y, uint32_t count,
                       const uint8_t *row) {
  Bitmap &bitmap = image.bitmap;
  const unsigned depth = image.depth;
  const unsigned channels = getFileChannels();
  const uint16_t maximum = bitmap.deep ? 65535 : 255;
  const auto sample = [&](size_t index) -> unsigned {
    if (depth == 8)
      return row[index];
    if (depth == 16)
      return util::readBE16(row + index * 2);
    const size_t bit = index * depth;
    return (row[bit / 8] >> (8 - depth - bit % 8)) & ((1u << depth) - 1);
  };

  for (uint32_t i = 0; i < count; ++i) {
    unsigned values[4] = {0, 0, 0, 0};

    for (unsigned c = 0; c < channels; ++c)
      values[c] = sample(size_t(i) * channels + c);

    unsigned out[4];

    switch (image.colorType) {
    case PNG_PALETTE: {
      const size_t index = values[0];

      if (index >= palette.size() / 3)
        return fail("palette index " + std::to_string(index) +
                    " is out of range");

      for (unsigned c = 0; c < 3; ++c)
        out[c] = palette[index * 3 + c];

      out[3] = index < transparency.size() ? transparency[index] : 255;
      break;
    }
    case PNG_GRAY:
    case PNG_RGB: {
      bool key = hasTransparency;

      for (unsigned c = 0; key && c < channels; ++c)
        key = values[c] == util::readBE16(transparency.data() + c * 2);

      // 255 is a multiple of 1, 3 and 15, the maxima of depths 1, 2 and 4.
      const unsigned factor = depth < 8 ? 255 / ((1u << depth) - 1) : 1;

      for (unsigned c = 0; c < channels; ++c)
        out[c] = values[c] * factor;

      out[channels] = key ? 0 : maximum;
      break;
    }
    default:
      for (unsigned c = 0; c < channels; ++c)
        out[c] = values[c];
    }

    if (image.cgbi) {
      // Premultiplied BGRA. Rounding here and in (c * a + 127) / 255 gives the
      // stored values again.
      std::swap(out[0], out[2]);

      if (channels == 3)
        out[3] = 255;

      for (unsigned c = 0; c < 3; ++c) {
        if (out[c] > out[3])
          return fail("CgBI pixel has a color above its alpha");
        out[c] = out[3] ? (out[c] * 255 + out[3] / 2) / out[3] : 0;
      }
    }

    const size_t at =
        (size_t(y) * image.width + pass.x + size_t(i) * pass.dx) *
        bitmap.channels;

    for (unsigned c = 0; c < bitmap.channels; ++c) {
      if (bitmap.deep)
        bitmap.samples16[at + c] = static_cast<uint16_t>(out[c]);
      else
        bitmap.samples8[at + c] = static_cast<uint8_t>(out[c]);
    }
  }

  return true;
}

bool Decoder::decodePass(const Pass &pass, const uint8_t *&raw,
                         util::Bytes &previous) {
  const uint32_t width = passSize(image.width, pass.x, pass.dx);
  const uint32_t height = passSize(image.height, pass.y, pass.dy);

  if (width == 0 || height == 0)
    return true;

  const unsigned bits = getFileChannels() * image.depth;
  const size_t rowSize = (size_t(width) * bits + 7) / 8;
  const size_t step = bits < 8 ? 1 : bits / 8;
  previous.assign(rowSize, 0);
  util::Bytes row(rowSize);

  for (uint32_t y = 0; y < height; ++y) {
    const uint8_t filter = *raw++;
    std::memcpy(row.data(), raw, rowSize);
    raw += rowSize;

    if (!unfilter(filter, row.data(), previous.data(), rowSize, step))
      return fail("unknown filter type " + std::to_string(filter));
    if (!storeRow(pass, pass.y + y * pass.dy, width, row.data()))
      return false;

    row.swap(previous);
  }

  return true;
}

// The bytes of the filtered rows of all passes and the number of these rows.
void Decoder::getRawSize(uint64_t &size, uint64_t &rows) const {
  const unsigned bits = getFileChannels() * image.depth;
  const Pass *passes = image.interlaced ? Adam7 : &WholeImage;
  const size_t passCount = image.interlaced ? 7 : 1;
  size = 0;
  rows = 0;

  // At most 8 bytes for each pixel and a byte for each row, which the limits
  // on the image keep far below 2^32.
  for (size_t i = 0; i < passCount; ++i) {
    const uint64_t width = passSize(image.width, passes[i].x, passes[i].dx);
    const uint64_t height = passSize(image.height, passes[i].y, passes[i].dy);

    if (width && height) {
      size += height * (1 + (width * bits + 7) / 8);
      rows += height;
    }
  }
}

bool Decoder::decodePixels() {
  const Pass *passes = image.interlaced ? Adam7 : &WholeImage;
  const size_t passCount = image.interlaced ? 7 : 1;
  uint64_t expected = 0, rows = 0;
  getRawSize(expected, rows);

  util::Bytes raw(static_cast<size_t>(expected));
  size_t produced = 0, used = 0;
  std::string reason;
  const compress::ZlibResult result =
      image.cgbi ? compress::decodeDeflate(compressed.data(), compressed.size(),
                                           raw.data(), raw.size(), produced,
                                           reason, &used)
                 : compress::decodeZlib(compressed.data(), compressed.size(),
                                        raw.data(), raw.size(), produced,
                                        reason, &used);

  if (result == compress::ZLIB_TOO_LARGE)
    return fail("image data is longer than the image or cut off");
  if (result != compress::ZLIB_OK)
    return fail("image data: " + reason);
  if (produced != raw.size())
    return fail("image data is shorter than the image");
  if (used != compressed.size())
    return fail("bytes after the compressed image data");

  util::Bytes().swap(compressed);

  Bitmap &bitmap = image.bitmap;
  bitmap.width = image.width;
  bitmap.height = image.height;
  bitmap.channels =
      image.colorType == PNG_GRAY || image.colorType == PNG_GRAY_ALPHA ? 2 : 4;
  bitmap.deep = image.depth == 16;

  if (bitmap.deep)
    bitmap.samples16.resize(bitmap.getSampleCount());
  else
    bitmap.samples8.resize(bitmap.getSampleCount());

  const uint8_t *at = raw.data();
  util::Bytes previous;

  for (size_t i = 0; i < passCount; ++i)
    if (!decodePass(passes[i], at, previous))
      return false;

  return true;
}

void appendChunk(util::Bytes &out, const char *type, const uint8_t *data,
                 size_t size) {
  util::appendBE32(out, static_cast<uint32_t>(size));
  const size_t start = out.size();
  out.insert(out.end(), type, type + 4);
  out.insert(out.end(), data, data + size);
  util::appendBE32(
      out, compress::crc32(0, out.data() + start, out.size() - start));
}

} // unnamed namespace

bool isImageSizeAllowed(uint32_t width, uint32_t height, unsigned channels,
                        bool deep) {
  if (width == 0 || height == 0 || width > MaxImageDimension ||
      height > MaxImageDimension)
    return false;

  const uint64_t pixels = uint64_t(width) * height;
  return pixels <= MaxImagePixels &&
         pixels * channels * (deep ? 2 : 1) <= MaxImageBytes;
}

bool readPngSize(const uint8_t *data, size_t size, uint32_t &width,
                 uint32_t &height) {
  if (size < 8 || std::memcmp(data, Signature, 8) != 0)
    return false;

  // IHDR comes first, in CgBI files after the CgBI chunk.
  for (size_t at = 8; size - at >= 16;) {
    const uint32_t length = util::readBE32(data + at);
    if (!std::memcmp(data + at + 4, "IHDR", 4)) {
      width = util::readBE32(data + at + 8);
      height = util::readBE32(data + at + 12);
      return true;
    }
    if (at != 8 || std::memcmp(data + at + 4, "CgBI", 4) != 0 ||
        length > size - at - 12)
      break;
    at += 12 + size_t(length);
  }
  return false;
}

bool decodePng(const uint8_t *data, size_t size, PngImage &image,
               std::string &error) {
  image = PngImage();
  Decoder decoder(image, error);

  if (size < 8 || std::memcmp(data, Signature, 8) != 0)
    return decoder.fail("not a PNG file");

  bool hasHeader = false, hasData = false, dataEnded = false, ended = false;
  bool hasExif = false, hasOrnt = false;
  size_t at = 8;

  while (!ended) {
    if (size - at < 12)
      return decoder.fail("cut off before the IEND chunk");

    const uint32_t length = util::readBE32(data + at);

    if (length > 0x7fffffffu)
      return decoder.fail("chunk length above 2^31 - 1");
    if (length > size - at - 12)
      return decoder.fail("chunk is longer than the file");

    const uint8_t *type = data + at + 4;

    for (unsigned i = 0; i < 4; ++i)
      if (!((type[i] >= 'A' && type[i] <= 'Z') ||
            (type[i] >= 'a' && type[i] <= 'z')))
        return decoder.fail("invalid chunk type");

    // The bit that PNG reserves, the case of the third letter.
    if (type[2] & 0x20)
      return decoder.fail("chunk type with the reserved bit");

    const std::string name(type, type + 4);
    const uint8_t *body = type + 4;

    if (compress::crc32(0, type, size_t(length) + 4) !=
        util::readBE32(body + length))
      return decoder.fail("wrong checksum of the " + name + " chunk");

    at += 12 + size_t(length);

    if (!hasHeader) {
      if (name == "CgBI" && !image.cgbi) {
        image.cgbi = true;
        continue;
      }
      if (name != "IHDR")
        return decoder.fail("the first chunk is not IHDR");
      if (!decoder.readHeader(body, length))
        return false;
      hasHeader = true;
      continue;
    }

    if (hasData && name != "IDAT")
      dataEnded = true;

    PngColor &color = image.color;
    // The chunks about colors come before PLTE and IDAT, at most once.
    const auto checkColor = [&](bool seen) {
      if (seen)
        return decoder.fail("second " + name + " chunk");
      if (hasData || !decoder.palette.empty())
        return decoder.fail(name + " after PLTE or IDAT");
      return true;
    };

    if (name == "IHDR") {
      return decoder.fail("second IHDR chunk");
    } else if (name == "PLTE") {
      if (!decoder.palette.empty() || hasData || decoder.hasTransparency)
        return decoder.fail("PLTE is repeated or out of order");
      if (!decoder.readPalette(body, length))
        return false;
    } else if (name == "IDAT") {
      if (dataEnded)
        return decoder.fail("the IDAT chunks are not in a row");
      if (image.colorType == PNG_PALETTE && decoder.palette.empty())
        return decoder.fail("no PLTE before IDAT");
      hasData = true;
      if (length > decoder.compressedLimit - decoder.compressed.size())
        return decoder.fail("more compressed data than the image can need");
      decoder.compressed.insert(decoder.compressed.end(), body, body + length);
    } else if (name == "IEND") {
      if (length != 0)
        return decoder.fail("IEND is not empty");
      ended = true;
    } else if (name == "tRNS") {
      if (image.cgbi)
        return decoder.fail("unsupported CgBI image with a tRNS chunk");
      if (decoder.hasTransparency || hasData)
        return decoder.fail("tRNS is repeated or out of order");
      if (!decoder.readTransparency(body, length))
        return false;
    } else if (name == "sRGB") {
      if (!checkColor(color.hasSrgb))
        return false;
      if (length != 1 || body[0] > 3)
        return decoder.fail("invalid sRGB chunk");
      color.hasSrgb = true;
    } else if (name == "iCCP") {
      if (!checkColor(!color.icc.empty()) || !decoder.readIcc(body, length))
        return false;
    } else if (name == "gAMA") {
      if (!checkColor(color.hasGamma))
        return false;
      if (length != 4 || util::readBE32(body) == 0)
        return decoder.fail("invalid gAMA chunk");
      color.hasGamma = true;
      color.gamma = util::readBE32(body);
    } else if (name == "cHRM") {
      if (!checkColor(color.hasChroma))
        return false;
      if (length != 32)
        return decoder.fail("invalid cHRM chunk");
      color.hasChroma = true;
      for (unsigned i = 0; i < 8; ++i)
        color.chroma[i] = util::readBE32(body + i * 4);
    } else if (name == "cICP") {
      if (!checkColor(color.hasCicp))
        return false;
      if (length != 4)
        return decoder.fail("invalid cICP chunk");
      color.hasCicp = true;
      std::memcpy(color.cicp, body, 4);
    } else if (name == "eXIf") {
      // Also accepted after the image data, where some encoders write it.
      if (hasExif)
        return decoder.fail("second eXIf chunk");
      hasExif = true;
      if (!decoder.readExif(body, length))
        return false;
    } else if (name == "orNT") {
      // Apple's chunk for the orientation, with the numbers of Exif.
      if (hasOrnt || length != 1)
        return decoder.fail("invalid orNT chunk");
      hasOrnt = true;
      if (body[0] != 1)
        return decoder.fail("unsupported orNT orientation " +
                            std::to_string(body[0]));
    } else if (name == "acTL") {
      return decoder.fail("animated PNG is not supported");
    } else if (!(type[0] & 0x20)) {
      return decoder.fail("unknown critical chunk " + name);
    }
  }

  if (!hasData)
    return decoder.fail("no IDAT chunk");
  if (at != size)
    return decoder.fail("bytes after the IEND chunk");

  return decoder.decodePixels();
}

bool encodePng(const Bitmap &bitmap, PngEncodeColor color, util::Bytes &out,
               std::string &error) {
  out.clear();

  const size_t count = bitmap.getSampleCount();

  if ((bitmap.channels != 2 && bitmap.channels != 4) ||
      !isImageSizeAllowed(bitmap.width, bitmap.height, bitmap.channels,
                          bitmap.deep) ||
      (bitmap.deep ? bitmap.samples16.size() : bitmap.samples8.size()) !=
          count) {
    error = "invalid bitmap";
    return false;
  }

  const auto sample = [&](size_t i) {
    return static_cast<uint8_t>((bitmap.get(i) * 255u + 32767) / 65535);
  };
  bool opaque = true;

  for (size_t i = bitmap.channels - 1; opaque && i < count;
       i += bitmap.channels)
    opaque = sample(i) == 255;

  if (bitmap.channels == 2 && !opaque) {
    error = "a gray image with alpha cannot be written";
    return false;
  }

  const unsigned channels = bitmap.channels == 2 ? 1 : opaque ? 3 : 4;
  const size_t rowSize = size_t(bitmap.width) * channels;
  util::Bytes filtered;
  filtered.reserve((rowSize + 1) * bitmap.height);
  util::Bytes previous(rowSize, 0), row(rowSize), candidate(rowSize),
      best(rowSize);

  for (uint32_t y = 0; y < bitmap.height; ++y) {
    for (uint32_t x = 0; x < bitmap.width; ++x)
      for (unsigned c = 0; c < channels; ++c)
        row[size_t(x) * channels + c] = sample(
            (size_t(y) * bitmap.width + x) * bitmap.channels + c);

    // The filter with the smallest sum of the absolute differences, as the
    // specification suggests.
    uint64_t bestSum = 0;
    uint8_t bestType = 0;

    for (uint8_t type = 0; type < 5; ++type) {
      uint64_t sum = 0;

      for (size_t i = 0; i < rowSize; ++i) {
        const int left = i < channels ? 0 : row[i - channels];
        const int corner = i < channels ? 0 : previous[i - channels];
        const int up = previous[i];
        const int prediction = type == 0   ? 0
                               : type == 1 ? left
                               : type == 2 ? up
                               : type == 3 ? (left + up) / 2
                                           : paeth(left, up, corner);
        candidate[i] = static_cast<uint8_t>(row[i] - prediction);
        sum += std::abs(static_cast<int8_t>(candidate[i]));
      }

      if (type == 0 || sum < bestSum) {
        bestSum = sum;
        bestType = type;
        best.swap(candidate);
      }
    }

    filtered.push_back(bestType);
    filtered.insert(filtered.end(), best.begin(), best.end());
    previous.swap(row);
  }

  util::Bytes compressed;

  if (!compress::encodeZlib(9, filtered.data(), filtered.size(), compressed,
                            error))
    return false;

  out.assign(Signature, Signature + 8);
  util::Bytes header;
  util::appendBE32(header, bitmap.width);
  util::appendBE32(header, bitmap.height);
  header.push_back(8);
  header.push_back(channels == 1 ? PNG_GRAY : channels == 3 ? PNG_RGB
                                                            : PNG_RGBA);
  header.resize(13, 0);
  appendChunk(out, "IHDR", header.data(), header.size());

  if (color == PNG_ENCODE_SRGB) {
    const uint8_t intent = 0;
    appendChunk(out, "sRGB", &intent, 1);
  }

  appendChunk(out, "IDAT", compressed.data(), compressed.size());
  appendChunk(out, "IEND", nullptr, 0);
  return true;
}

} // namespace image
