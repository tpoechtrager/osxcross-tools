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

#ifndef OSXCROSS_COMMON_FORMATS_COMPRESS_LZFSE_H
#define OSXCROSS_COMMON_FORMATS_COMPRESS_LZFSE_H

// LZFSE, the compression of Apple Archive streams, AEA files, ULFO disk
// images and HFS+ files (decmpfs types 11 and 12), on top of the LZFSE
// library of Apple, which only lzfse.cpp includes (see
// third_party/lzfse/README.md). The library is part of the build only with
// LZFSE=1. Without it, lzfseAvailable() is false and the functions fail with
// a reason that names the setting, so that the tools can say "not
// supported" and how to get it.
//
// A buffer holds one or more blocks and ends with the block "bvx$". A block is
// stored ("bvx-"), compressed with LZFSE ("bvx1", "bvx2") or with LZVN
// ("bvxn", see lzvn.h).

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace compress {

// True if the tool was built with the LZFSE library (LZFSE=1).
bool lzfseAvailable();

// The reason that the functions give if it was not.
const char *lzfseUnavailableReason();

// Decodes the LZFSE data in in[0, inSize) into out[0, outCapacity);
// 'outSize' is the number of bytes written. Bytes after the end block are
// ignored. The library cannot tell a full buffer from a stream that is too
// long (or cut off in some blocks), so the result is "output too large" if
// the data fills 'outCapacity'; a caller that knows the size passes one byte
// more than that. Fails with a
// lower case reason without a period if the data is wrong or cut off.
bool decodeLzfse(const uint8_t *in, size_t inSize, uint8_t *out,
                 size_t outCapacity, size_t &outSize, std::string &error);

// Compresses 'size' bytes (0 is allowed) into one LZFSE stream, for the
// blocks of ULFO disk images, the tests and the test of a system library.
bool encodeLzfse(const uint8_t *data, size_t size, std::vector<uint8_t> &out,
                 std::string &error);

} // namespace compress

#endif // OSXCROSS_COMMON_FORMATS_COMPRESS_LZFSE_H
