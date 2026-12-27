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

#include "common/formats/compress/zlib.h"

#include <libdeflate.h>

#include "common/base/util/bytes.h"

namespace compress {

uint32_t crc32(uint32_t crc, const uint8_t *data, size_t size) {
  return libdeflate_crc32(crc, data, size);
}

namespace {

// The product of two polynomials modulo that of CRC-32, all with the
// coefficient of x^0 in the highest bit; 'a' must not be 0.
uint32_t multiplyModCrc32(uint32_t a, uint32_t b) {
  uint32_t product = 0;

  for (uint32_t bit = 0x80000000u;; bit >>= 1) {
    if (a & bit) {
      product ^= b;

      if ((a & (bit - 1)) == 0)
        return product;
    }

    b = b & 1 ? (b >> 1) ^ 0xedb88320u : b >> 1;
  }
}

} // unnamed namespace

uint32_t crc32Zeros(uint32_t crc, uint64_t length) {
  // A zero byte multiplies the register by x^8.
  uint32_t factor = 0x80000000u; // x^0
  uint32_t power = 0x00800000u;  // x^8

  for (; length > 0; length >>= 1) {
    if (length & 1)
      factor = multiplyModCrc32(factor, power);

    power = multiplyModCrc32(power, power);
  }

  return ~multiplyModCrc32(factor, ~crc);
}

bool encodeDeflate(int level, const uint8_t *data, size_t size,
                   std::vector<uint8_t> &out, std::string &error) {
  out.clear();

  if (level < 1 || level > 12) {
    error = "invalid zlib compression level";
    return false;
  }

  libdeflate_compressor *compressor = libdeflate_alloc_compressor(level);

  if (compressor == nullptr) {
    error = "out of memory";
    return false;
  }

  const size_t bound = libdeflate_deflate_compress_bound(compressor, size);
  out.resize(bound);
  const size_t used = libdeflate_deflate_compress(compressor, data, size,
                                                  out.data(), bound);
  libdeflate_free_compressor(compressor);

  if (used == 0) {
    out.clear();
    error = "zlib output buffer too small";
    return false;
  }

  out.resize(used);
  return true;
}

bool encodeZlib(int level, const uint8_t *data, size_t size,
                std::vector<uint8_t> &out, std::string &error) {
  std::vector<uint8_t> deflated;
  out.clear();

  if (!encodeDeflate(level, data, size, deflated, error))
    return false;

  out.reserve(2 + deflated.size() + 4);
  out.push_back(0x78);
  out.push_back(0xda);
  out.insert(out.end(), deflated.begin(), deflated.end());
  const uint32_t adler = libdeflate_adler32(1, data, size);

  for (int shift = 24; shift >= 0; shift -= 8)
    out.push_back(static_cast<uint8_t>(adler >> shift));

  return true;
}

ZlibResult decodeDeflate(const uint8_t *in, size_t inSize, uint8_t *out,
                         size_t outCapacity, size_t &outSize,
                         std::string &error, size_t *used) {
  outSize = 0;

  libdeflate_decompressor *decompressor = libdeflate_alloc_decompressor();

  if (decompressor == nullptr) {
    error = "out of memory";
    return ZLIB_FAILED;
  }

  size_t consumed = 0;
  size_t produced = 0;
  const libdeflate_result result = libdeflate_deflate_decompress_ex(
      decompressor, in, inSize, out, outCapacity, &consumed, &produced);
  libdeflate_free_decompressor(decompressor);

  if (result == LIBDEFLATE_INSUFFICIENT_SPACE) {
    error = "decompressed data is too large";
    return ZLIB_TOO_LARGE;
  }

  if (result != LIBDEFLATE_SUCCESS) {
    // libdeflate gives the same result for corrupt and for cut-off data.
    error = "corrupt or cut-off compressed data";
    return ZLIB_FAILED;
  }

  outSize = produced;

  if (used)
    *used = consumed;

  return ZLIB_OK;
}

ZlibResult decodeZlib(const uint8_t *in, size_t inSize, uint8_t *out,
                      size_t outCapacity, size_t &outSize,
                      std::string &error, size_t *used) {
  outSize = 0;

  if (inSize < 2) {
    error = "unexpected end of compressed data";
    return ZLIB_FAILED;
  }

  const unsigned cmf = in[0];
  const unsigned flg = in[1];

  if ((cmf & 15) != 8 || (cmf >> 4) > 7) {
    error = "unsupported zlib compression method";
    return ZLIB_FAILED;
  }

  if ((cmf << 8 | flg) % 31 != 0) {
    error = "invalid zlib header";
    return ZLIB_FAILED;
  }

  if (flg & 0x20) {
    error = "zlib data needs a preset dictionary";
    return ZLIB_FAILED;
  }

  size_t consumed = 0;
  size_t produced = 0;
  const ZlibResult result = decodeDeflate(in + 2, inSize - 2, out, outCapacity,
                                          produced, error, &consumed);

  if (result != ZLIB_OK)
    return result;

  if (inSize - 2 - consumed < 4) {
    error = "unexpected end of compressed data";
    return ZLIB_FAILED;
  }

  const uint8_t *p = in + 2 + consumed;
  const uint32_t expected = util::readBE32(p);

  if (libdeflate_adler32(1, out, produced) != expected) {
    error = "zlib checksum mismatch";
    return ZLIB_FAILED;
  }

  outSize = produced;

  if (used)
    *used = 2 + consumed + 4;

  return ZLIB_OK;
}

} // namespace compress
