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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "compress/gzip.h"

#include <libdeflate.h>

namespace compress {

bool encodeGzipBlock(int level, const uint8_t *data, size_t size,
                     std::vector<uint8_t> &member, std::string &error) {
  member.clear();

  if (level < GzipMinLevel || level > GzipMaxLevel) {
    error = "invalid gzip compression level";
    return false;
  }

  libdeflate_compressor *compressor = libdeflate_alloc_compressor(level);

  if (compressor == nullptr) {
    error = "out of memory";
    return false;
  }

  member.resize(libdeflate_gzip_compress_bound(compressor, size));
  const size_t used =
      libdeflate_gzip_compress(compressor, data, size, member.data(),
                               member.size());
  libdeflate_free_compressor(compressor);

  if (used == 0) {
    member.clear();
    error = "gzip output buffer too small";
    return false;
  }

  member.resize(used);
  return true;
}

} // namespace compress
