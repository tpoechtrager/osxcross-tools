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

#include "common/formats/compress/gzip-reference.h"

#include <libdeflate.h>

#include <algorithm>

namespace compress {

GzipReferenceResult decodeGzipReference(const uint8_t *in, size_t inSize,
                                        size_t limit,
                                        std::vector<uint8_t> &out,
                                        std::string &error) {
  out.clear();
  libdeflate_decompressor *decompressor = libdeflate_alloc_decompressor();

  if (decompressor == nullptr) {
    error = "out of memory";
    return GZIP_REFERENCE_FAILED;
  }

  GzipReferenceResult result = GZIP_REFERENCE_OK;
  size_t position = 0;
  size_t used = 0;
  size_t capacity = std::min<size_t>(limit, 64u << 10);
  out.resize(capacity);

  for (bool first = true; result == GZIP_REFERENCE_OK; first = false) {
    if (!first && (inSize - position < 2 || in[position] != 0x1f ||
                   in[position + 1] != 0x8b))
      break;

    size_t consumed = 0, produced = 0;
    const libdeflate_result status = libdeflate_gzip_decompress_ex(
        decompressor, in + position, inSize - position, out.data() + used,
        capacity - used, &consumed, &produced);

    if (status == LIBDEFLATE_INSUFFICIENT_SPACE) {
      if (capacity >= limit) {
        result = GZIP_REFERENCE_TOO_LARGE;
      } else {
        capacity = std::min<size_t>(limit, capacity * 2);
        out.resize(capacity);
      }

      // The member is decoded again into the larger buffer; it started with
      // the magic number, or libdeflate would not have got this far.
      continue;
    }

    if (status != LIBDEFLATE_SUCCESS) {
      error = "invalid gzip data";
      result = GZIP_REFERENCE_FAILED;
      break;
    }

    used += produced;
    position += consumed;
  }

  libdeflate_free_decompressor(decompressor);
  out.resize(result == GZIP_REFERENCE_OK ? used : 0);
  return result;
}

} // namespace compress
