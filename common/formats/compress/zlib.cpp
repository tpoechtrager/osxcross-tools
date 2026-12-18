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

namespace compress {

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
  const uint32_t expected = static_cast<uint32_t>(p[0]) << 24 |
                            static_cast<uint32_t>(p[1]) << 16 |
                            static_cast<uint32_t>(p[2]) << 8 | p[3];

  if (libdeflate_adler32(1, out, produced) != expected) {
    error = "zlib checksum mismatch";
    return ZLIB_FAILED;
  }

  outSize = produced;
  return ZLIB_OK;
}

} // namespace compress
