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

#ifndef OSXCROSS_COMMON_FORMATS_COMPRESS_GZIP_H
#define OSXCROSS_COMMON_FORMATS_COMPRESS_GZIP_H

// gzip output on top of libdeflate, which only gzip.cpp uses (see
// third_party/libdeflate/README.md). A stream is cut into blocks that are
// compressed on their own into complete gzip members, so that many threads
// can encode the blocks of one or several streams at the same time. The
// members one after the other are a valid gzip file (RFC 1952, section 2.2),
// which gzip, Python and tar read as one stream.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace compress {

const int GzipMinLevel = 1;
const int GzipMaxLevel = 12;
const int GzipDefaultLevel = 6;

// The size of the blocks of input of a stream: 4 MiB, which at level 6 is
// 0.15% larger than 16 MiB on the macOS SDK of Xcode 27.3 and 0.7% smaller
// than 1 MiB.
const size_t GzipBlockSize = 4u << 20;

// The memory that the state of one encoder needs at 'level', in bytes
// (without the input and the output); 0 for an invalid level. Measured with
// libdeflate 1.27: 0.2 MiB at level 1, 0.7 at 2 to 4, 0.9 at 5 to 9 and 8.6
// at 10 to 12.
uint64_t gzipEncoderMemory(int level);

// Compresses 'size' bytes (0 is allowed) into one gzip member in 'member'.
// The header has no name and no time, and the OS byte is 255 (unknown), so
// the bytes depend only on 'data' and 'level' (1 to 12; XFL is 4 for
// level 1, 2 for levels 8 and above and 0 between, as libdeflate writes it)
// and not on the machine, the thread or the libdeflate CPU features. Blocks are
// independent, so any number of threads can call this at the same time.
bool encodeGzipBlock(int level, const uint8_t *data, size_t size,
                     std::vector<uint8_t> &member, std::string &error);

} // namespace compress

#endif // OSXCROSS_COMMON_FORMATS_COMPRESS_GZIP_H
