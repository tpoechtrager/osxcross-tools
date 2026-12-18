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

#ifndef XC_SDK_GEN_COMPRESS_BZIP2_H
#define XC_SDK_GEN_COMPRESS_BZIP2_H

// A decoder for bzip2 data (the "BZh" format of bzip2 0.9.5 and later), for
// the blocks of UDBZ disk images. It decodes from a buffer into a buffer, so
// that many threads can decode blocks at the same time. Each call holds the
// tables of one bzip2 block (up to 900000 symbols, about 3.6 MB).

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace compress {

// Decodes one or more concatenated bzip2 streams in [in, in + inSize) into
// 'out'. The CRC of every block and of every stream is verified. Bytes
// after the last stream that do not start another one are ignored, as libbz2
// and the bzip2 tool do. Fails with a message if the data is
// corrupt or truncated, if it uses the obsolete randomization of blocks, or
// if the output does not fit into 'outCapacity' ("output too large").
// 'outSize' is how much of 'out' was used.
bool decodeBzip2(const uint8_t *in, size_t inSize, uint8_t *out,
                 size_t outCapacity, size_t &outSize, std::string &error);

// The same into a vector, for data of an unknown size; fails if the result
// would be larger than 'maxSize'.
bool decodeBzip2(const uint8_t *in, size_t inSize, std::vector<uint8_t> &out,
                 size_t maxSize, std::string &error);

} // namespace compress

#endif // XC_SDK_GEN_COMPRESS_BZIP2_H
