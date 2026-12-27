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

// The files come from scripts/fixtures/png.py, which has its own encoder.

#include "common/formats/image/png.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/compress/zlib.h"
#include "common/tests/harness/fixtures.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

using namespace image;

namespace {

// The format of the expected output of the fixtures.
util::Bytes serialize(const PngImage &png) {
  const Bitmap &bitmap = png.bitmap;
  char head[64];
  const int length = std::snprintf(
      head, sizeof(head), "%u %u %u %u\n", bitmap.width, bitmap.height,
      unsigned(bitmap.channels), bitmap.deep ? 16u : 8u);
  util::Bytes out(head, head + length);

  if (bitmap.deep)
    for (const uint16_t value : bitmap.samples16)
      util::appendBE16(out, value);
  else
    out.insert(out.end(), bitmap.samples8.begin(), bitmap.samples8.end());

  return out;
}

Bitmap makeBitmap(uint32_t width, uint32_t height, uint8_t channels,
                  bool opaque) {
  Bitmap bitmap;
  bitmap.width = width;
  bitmap.height = height;
  bitmap.channels = channels;
  bitmap.samples8.resize(bitmap.getSampleCount());

  for (size_t i = 0; i < bitmap.samples8.size(); ++i)
    bitmap.samples8[i] = static_cast<uint8_t>(i * 7 + i / 11);

  if (opaque)
    for (size_t i = channels - 1u; i < bitmap.samples8.size(); i += channels)
      bitmap.samples8[i] = 255;

  return bitmap;
}

// Decodes a PNG with a chunk by chunk reader in Python, which undoes the
// filters on its own, and prints the header, the chunk names and the pixels.
const char *const PythonDecoder = R"(
import struct, sys, zlib
data = open(sys.argv[1], "rb").read()
assert data[:8] == b"\x89PNG\r\n\x1a\n"
at, names, idat = 8, [], b""
while at < len(data):
    size, name = struct.unpack(">I4s", data[at:at + 8])
    body = data[at + 8:at + 8 + size]
    assert zlib.crc32(name + body) == struct.unpack(
        ">I", data[at + 8 + size:at + 12 + size])[0]
    names.append(name.decode())
    if name == b"IHDR":
        width, height, depth, color = struct.unpack(">IIBB", body[:10])
    if name == b"IDAT":
        idat += body
    at += 12 + size
channels = {0: 1, 2: 3, 6: 4}[color]
raw = zlib.decompress(idat)
row, previous, at, pixels = width * channels, bytes(width * channels), 0, b""
for y in range(height):
    kind, line = raw[at], bytearray(raw[at + 1:at + 1 + row])
    at += 1 + row
    for i in range(row):
        a = line[i - channels] if i >= channels else 0
        b = previous[i]
        c = previous[i - channels] if i >= channels else 0
        p = a + b - c
        pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
        near = a if pa <= pb and pa <= pc else b if pb <= pc else c
        line[i] = (line[i] + (0, a, b, (a + b) // 2, near)[kind]) & 255
    previous = bytes(line)
    pixels += previous
assert at == len(raw)
print(width, height, depth, color, ",".join(names))
print(pixels.hex())
)";

std::string hex(const util::Bytes &data) {
  static const char Digits[] = "0123456789abcdef";
  std::string out;

  for (const uint8_t byte : data) {
    out += Digits[byte >> 4];
    out += Digits[byte & 15];
  }

  return out;
}

std::string decodeWithPython(const util::Bytes &png) {
  const std::string path = ut::tmpDir() + "/encoded.png";
  if (!ut::writeFile(path, std::string(png.begin(), png.end())))
    FAIL("cannot write " + path);
  return harness::runPython(PythonDecoder, {path}).out;
}

} // unnamed namespace

TEST("png: the cases of the fixtures") {
  for (const harness::Case &entry : harness::loadCases("png")) {
    PngImage png;
    std::string error;
    const bool ok = decodePng(entry.input.data(), entry.input.size(), png,
                              error);

    if (ok != entry.ok)
      FAIL(entry.name + ": " + (ok ? "was decoded" : error));

    if (entry.ok) {
      if (serialize(png) != entry.expected)
        FAIL(entry.name + ": wrong pixels");
    } else if (error.find(entry.format) == std::string::npos) {
      FAIL(entry.name + ": " + error);
    }
  }
}

TEST("png: the chunks about colors") {
  util::Bytes file = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
  const auto add = [&file](const char *name, const util::Bytes &body) {
    util::appendBE32(file, static_cast<uint32_t>(body.size()));
    const size_t start = file.size();
    file.insert(file.end(), name, name + 4);
    file.insert(file.end(), body.begin(), body.end());
    util::appendBE32(
        file, compress::crc32(0, file.data() + start, file.size() - start));
  };
  util::Bytes compressed;
  std::string error;
  const util::Bytes profile(20000, 'p');
  CHECK(compress::encodeZlib(6, profile.data(), profile.size(), compressed,
                             error));
  util::Bytes iccp = {'n', 0, 0};
  iccp.insert(iccp.end(), compressed.begin(), compressed.end());
  util::Bytes chroma;
  for (uint32_t i = 1; i <= 8; ++i)
    util::appendBE32(chroma, i * 1000);
  const util::Bytes pixel = {0, 1, 2, 3};
  CHECK(compress::encodeZlib(6, pixel.data(), pixel.size(), compressed,
                             error));

  add("IHDR", {0, 0, 0, 1, 0, 0, 0, 1, 8, 2, 0, 0, 0});
  add("sRGB", {1});
  add("iCCP", iccp);
  add("gAMA", {0, 0, 0xb1, 0x8f});
  add("cHRM", chroma);
  add("cICP", {12, 13, 0, 1});
  add("orNT", {1});
  add("IDAT", compressed);
  add("IEND", {});

  PngImage png;
  CHECK(decodePng(file.data(), file.size(), png, error));
  CHECK(png.color.hasSrgb);
  CHECK(png.color.icc == profile);
  CHECK(png.color.hasGamma);
  CHECK_EQ(png.color.gamma, 45455u);
  CHECK(png.color.hasChroma);
  CHECK_EQ(png.color.chroma[0], 1000u);
  CHECK_EQ(png.color.chroma[7], 8000u);
  CHECK(png.color.hasCicp);
  CHECK_EQ(png.color.cicp[0], 12);
}

TEST("png: another decoder reads what is encoded") {
  const struct {
    uint8_t channels;
    bool opaque;
    unsigned color;
    PngEncodeColor chunk;
  } cases[] = {{4, false, 6, PNG_ENCODE_SRGB},
               {4, true, 2, PNG_ENCODE_PLAIN},
               {2, true, 0, PNG_ENCODE_PLAIN}};

  for (const auto &entry : cases) {
    const Bitmap bitmap = makeBitmap(23, 17, entry.channels, entry.opaque);
    util::Bytes file;
    std::string error;
    CHECK(encodePng(bitmap, entry.chunk, file, error));

    util::Bytes pixels;
    const unsigned stored = entry.color == 6 ? 4 : entry.color == 2 ? 3 : 1;
    for (size_t i = 0; i < bitmap.samples8.size(); ++i)
      if (i % entry.channels < stored)
        pixels.push_back(bitmap.samples8[i]);

    CHECK_EQ(decodeWithPython(file),
             "23 17 8 " + std::to_string(entry.color) + " IHDR," +
                 (entry.chunk == PNG_ENCODE_SRGB ? "sRGB," : "") +
                 "IDAT,IEND\n" + hex(pixels) + "\n");

    PngImage png;
    CHECK(decodePng(file.data(), file.size(), png, error));
    CHECK_EQ(png.color.hasSrgb, entry.chunk == PNG_ENCODE_SRGB);
  }
}

TEST("png: deep samples are rounded to 8 bits") {
  Bitmap bitmap;
  bitmap.width = 3;
  bitmap.height = 1;
  bitmap.channels = 4;
  bitmap.deep = true;
  // 128.5 is between 0 and 1 of 8 bits, 65406.5 between 254 and 255.
  bitmap.samples16 = {0,   128,   129,   65535, 257,   385,
                      386, 65535, 65406, 65407, 65535, 65535};
  util::Bytes file;
  std::string error;
  CHECK(encodePng(bitmap, PNG_ENCODE_PLAIN, file, error));
  CHECK_EQ(decodeWithPython(file),
           std::string("3 1 8 2 IHDR,IDAT,IEND\n000001010102feffff\n"));
}

TEST("png: invalid bitmaps are not encoded") {
  util::Bytes file;
  std::string error;
  CHECK(!encodePng(makeBitmap(2, 2, 2, false), PNG_ENCODE_PLAIN, file, error));
  CHECK_EQ(error, "a gray image with alpha cannot be written");

  Bitmap bitmap = makeBitmap(2, 2, 4, true);
  bitmap.samples8.pop_back();
  CHECK(!encodePng(bitmap, PNG_ENCODE_PLAIN, file, error));
  CHECK_EQ(error, "invalid bitmap");

  CHECK(!encodePng(makeBitmap(2, 2, 3, false), PNG_ENCODE_PLAIN, file, error));
  CHECK(!encodePng(makeBitmap(0, 2, 4, false), PNG_ENCODE_PLAIN, file, error));
}

TEST("png: the size is read from the header alone") {
  const uint8_t plain[] = {0x89, 'P', 'N', 'G', 13,  10,  26,  10,
                           0,    0,   0,   13,  'I', 'H', 'D', 'R',
                           0,    0,   1,   2,   0,   3,   0,   4};
  uint32_t width = 0, height = 0;
  REQUIRE(image::readPngSize(plain, sizeof(plain), width, height));
  CHECK_EQ(width, 0x102u);
  CHECK_EQ(height, 0x30004u);
  CHECK(!image::readPngSize(plain, sizeof(plain) - 1, width, height));

  const uint8_t cgbi[] = {0x89, 'P', 'N', 'G', 13,   10,  26,  10,  0,  0,
                          0,    4,   'C', 'g', 'B',  'I', 0x50, 0,  32, 2,
                          0,    0,   0,   0,   0,    0,   0,   13,  'I', 'H',
                          'D',  'R', 0,   0,   0,    5,   0,   0,   0,  6};
  REQUIRE(image::readPngSize(cgbi, sizeof(cgbi), width, height));
  CHECK_EQ(width, 5u);
  CHECK_EQ(height, 6u);

  // A first chunk that is longer than the file.
  uint8_t cut[sizeof(cgbi)];
  std::memcpy(cut, cgbi, sizeof(cgbi));
  cut[8] = 0xff;
  CHECK(!image::readPngSize(cut, sizeof(cut), width, height));
}
