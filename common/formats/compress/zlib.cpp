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

bool encodeZlib(int level, const uint8_t *data, size_t size,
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
  out.resize(2 + bound + 4);
  const size_t used = libdeflate_deflate_compress(compressor, data, size,
                                                  out.data() + 2, bound);
  libdeflate_free_compressor(compressor);

  if (used == 0) {
    out.clear();
    error = "zlib output buffer too small";
    return false;
  }

  out[0] = 0x78;
  out[1] = 0xda;
  const uint32_t adler = libdeflate_adler32(1, data, size);
  uint8_t *tail = out.data() + 2 + used;
  tail[0] = static_cast<uint8_t>(adler >> 24);
  tail[1] = static_cast<uint8_t>(adler >> 16);
  tail[2] = static_cast<uint8_t>(adler >> 8);
  tail[3] = static_cast<uint8_t>(adler);
  out.resize(2 + used + 4);
  return true;
}

ZlibResult decodeZlib(const uint8_t *in, size_t inSize, uint8_t *out,
                      size_t outCapacity, size_t &outSize,
                      std::string &error) {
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

  libdeflate_decompressor *decompressor = libdeflate_alloc_decompressor();

  if (decompressor == nullptr) {
    error = "out of memory";
    return ZLIB_FAILED;
  }

  size_t used = 0;
  size_t produced = 0;
  const libdeflate_result result = libdeflate_deflate_decompress_ex(
      decompressor, in + 2, inSize - 2, out, outCapacity, &used, &produced);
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

  if (inSize - 2 - used < 4) {
    error = "unexpected end of compressed data";
    return ZLIB_FAILED;
  }

  const uint8_t *p = in + 2 + used;
  const uint32_t expected = util::readBE32(p);

  if (libdeflate_adler32(1, out, produced) != expected) {
    error = "zlib checksum mismatch";
    return ZLIB_FAILED;
  }

  outSize = produced;
  return ZLIB_OK;
}

} // namespace compress
