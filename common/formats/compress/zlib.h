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

#ifndef OSXCROSS_COMMON_FORMATS_COMPRESS_ZLIB_H
#define OSXCROSS_COMMON_FORMATS_COMPRESS_ZLIB_H

// A decoder for zlib data (RFC 1950) on top of libdeflate, which only
// zlib.cpp and gzip.cpp include (see third_party/libdeflate/README.md). It
// decodes a whole buffer into a buffer of a known size, which is what the
// XAR table of contents, the blocks of UDIF images and the chunks of
// compressed HFS+ files are. libdeflate itself reports only "bad data" for a
// wrong header, a corrupt stream, cut-off data and a wrong Adler-32, so the
// header and the checksum are read here to give a reason.

#include <cstddef>
#include <cstdint>
#include <string>

namespace compress {

enum ZlibResult {
  ZLIB_OK,
  ZLIB_TOO_LARGE, // the data decodes to more than the output buffer holds
                  // (cut-off data can look like this, see decodeZlib)
  ZLIB_FAILED     // 'error' says why
};

// Decodes one zlib stream from in[0, inSize) into out[0, outCapacity).
// 'outSize' is the number of bytes written. Bytes after the end of the
// stream are ignored. A wrong header, corrupt or cut-off data and a wrong
// Adler-32 give ZLIB_FAILED with a lower case text without a period.
// ZLIB_TOO_LARGE sets 'error' to "decompressed data is too large". Cut-off
// data can give this too, because libdeflate then decodes the missing end as
// zero bits, which may produce more output than the buffer holds.
ZlibResult decodeZlib(const uint8_t *in, size_t inSize, uint8_t *out,
                      size_t outCapacity, size_t &outSize,
                      std::string &error);

} // namespace compress

#endif // OSXCROSS_COMMON_FORMATS_COMPRESS_ZLIB_H
