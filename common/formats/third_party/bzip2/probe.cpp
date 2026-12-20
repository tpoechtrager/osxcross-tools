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

// The test of the system libbz2 (see ../system-probe.sh): it decodes two
// bzip2 streams that Python wrote, like common/formats/compress/bzip2.cpp
// does, and compresses and decodes a fixed buffer. The header of bzip2 has no
// version, so the version that BZ2_bzlibVersion() reports is only printed.
//
// "probe" prints the version of the library and exits with 0 if everything
// is right. Otherwise it prints the reason and exits with 1.

#include "common/formats/third_party/probe-data.h"

#include <bzlib.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

// 'plain' of probe::knownText(), compressed by Python's bz2 module at level 9.
const uint8_t KnownBzip2[] = {
    0x42, 0x5a, 0x68, 0x39, 0x31, 0x41, 0x59, 0x26, 0x53, 0x59, 0x9d, 0x6e,
    0x42, 0x90, 0x00, 0x02, 0x2f, 0xd9, 0x80, 0x00, 0x10, 0x40, 0x02, 0x7f,
    0xe0, 0x1e, 0x89, 0xd8, 0x40, 0x20, 0x00, 0x90, 0x28, 0x00, 0x1a, 0x06,
    0x4c, 0x80, 0xa5, 0x54, 0x00, 0x34, 0x06, 0x4d, 0x3d, 0x4c, 0x84, 0xf4,
    0x26, 0x62, 0x66, 0x27, 0xb1, 0x38, 0x89, 0xcc, 0x4e, 0x82, 0x75, 0x13,
    0xb0, 0x99, 0x09, 0xdc, 0x4f, 0x02, 0x79, 0x13, 0xd0, 0x9a, 0x09, 0x81,
    0x30, 0x26, 0x82, 0x6a, 0x27, 0xd1, 0x35, 0x13, 0x41, 0x30, 0x27, 0xc1,
    0x30, 0x27, 0x01, 0x30, 0x27, 0xf1, 0x77, 0x24, 0x53, 0x85, 0x09, 0x09,
    0xd6, 0xe4, 0x29, 0x00
};

// The same text reversed, at level 1.
const uint8_t KnownBzip2Reversed[] = {
    0x42, 0x5a, 0x68, 0x31, 0x31, 0x41, 0x59, 0x26, 0x53, 0x59, 0x93, 0xb0,
    0x15, 0xcd, 0x00, 0x00, 0x13, 0xd9, 0x80, 0x00, 0x10, 0x40, 0x02, 0x7f,
    0xe0, 0x1e, 0x89, 0xd8, 0x40, 0x20, 0x00, 0x90, 0x28, 0x00, 0x1a, 0x06,
    0x4c, 0x80, 0xa5, 0x54, 0x34, 0x00, 0xd0, 0x34, 0xd3, 0xd4, 0xc0, 0x99,
    0x09, 0xa8, 0x98, 0x13, 0x41, 0x39, 0x09, 0xcc, 0x4e, 0x82, 0x75, 0x13,
    0xb0, 0x9d, 0xc4, 0xcc, 0x4f, 0x02, 0x79, 0x13, 0x31, 0x34, 0x13, 0xd0,
    0x9f, 0x44, 0xf6, 0x26, 0xa2, 0x64, 0x26, 0x42, 0x6e, 0x13, 0x41, 0x30,
    0x26, 0x04, 0xc0, 0x98, 0x13, 0xf8, 0xbb, 0x92, 0x29, 0xc2, 0x84, 0x84,
    0x9d, 0x80, 0xae, 0x68
};

int fail(const std::string &reason) {
  printf("%s\n", reason.c_str());
  return 1;
}

bool decode(const uint8_t *in, size_t inSize, std::vector<uint8_t> &out,
            size_t outSize) {
  bz_stream stream;
  memset(&stream, 0, sizeof(stream));

  if (BZ2_bzDecompressInit(&stream, 0, 0) != BZ_OK)
    return false;

  out.assign(outSize, 0);
  stream.next_in = reinterpret_cast<char *>(const_cast<uint8_t *>(in));
  stream.avail_in = static_cast<unsigned>(inSize);
  stream.next_out = reinterpret_cast<char *>(out.data());
  stream.avail_out = static_cast<unsigned>(outSize);
  const int result = BZ2_bzDecompress(&stream);
  const bool ok = result == BZ_STREAM_END && stream.avail_out == 0;
  BZ2_bzDecompressEnd(&stream);
  return ok;
}

} // namespace

int main() {
  const std::string text = probe::knownText();
  std::vector<uint8_t> out;

  if (!decode(KnownBzip2, sizeof(KnownBzip2), out, text.size()) ||
      std::string(out.begin(), out.end()) != text)
    return fail("cannot decode the known bzip2 stream");

  const std::string reversed(text.rbegin(), text.rend());

  if (!decode(KnownBzip2Reversed, sizeof(KnownBzip2Reversed), out,
              reversed.size()) ||
      std::string(out.begin(), out.end()) != reversed)
    return fail("cannot decode the second known bzip2 stream");

  std::vector<uint8_t> broken(KnownBzip2, KnownBzip2 + sizeof(KnownBzip2));
  broken[broken.size() / 2] ^= 0x10;

  if (decode(broken.data(), broken.size(), out, text.size()))
    return fail("a corrupt bzip2 stream is not found");

  // The data of the tool's tests, through the compressor of the library.
  const std::vector<uint8_t> data = probe::testData();
  unsigned packedSize = static_cast<unsigned>(data.size() + data.size() / 50 +
                                              1000);
  std::vector<uint8_t> packed(packedSize);

  if (BZ2_bzBuffToBuffCompress(
          reinterpret_cast<char *>(packed.data()), &packedSize,
          reinterpret_cast<char *>(const_cast<uint8_t *>(data.data())),
          static_cast<unsigned>(data.size()), 9, 0, 0) != BZ_OK)
    return fail("cannot compress the test data");

  if (!decode(packed.data(), packedSize, out, data.size()) || out != data)
    return fail("cannot decode the test data that it compressed");

  printf("libbz2 %s\n", BZ2_bzlibVersion());
  return 0;
}
