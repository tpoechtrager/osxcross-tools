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

#ifndef OSXCROSS_COMMON_FORMATS_COMPRESS_LZVN_H
#define OSXCROSS_COMMON_FORMATS_COMPRESS_LZVN_H

// A decoder for LZVN, the byte oriented LZ compression of Apple that HFS+
// uses for decmpfs types 7 and 8 and that LZFSE uses for small blocks. It is
// written from the format, with no code of Apple's library. The stream is a
// sequence of opcodes. The first byte tells what the opcode is and how long;
// L is a number of literal bytes that follow it, M a match length, and D the
// match distance (the number of bytes back from the end of the output; the
// bytes are copied one by one, so a match may overlap what it writes):
//
//   LLMMMDDD DDDDDDDD            small distance: L 0 to 3, M 3 to 10, D 11 bits
//   101LLMMM DDDDDDMM DDDDDDDD   medium: L 0 to 3, M 3 to 34, D 14 bits
//   LLMMM111 D0 D1               large distance: D 16 bits, little-endian
//   LLMMM110                     the distance of the opcode before
//   1111MMMM                     a match of M (1 to 15), the distance before
//   11110000 MMMMMMMM            a match of M + 16, the distance before
//   1110LLLL                     L (1 to 15) literal bytes only
//   11100000 LLLLLLLL            L + 16 literal bytes only
//   00001110, 00010110           no operation (one byte)
//   00000110, then 7 zero bytes  the end of the stream
//
// The literal bytes follow the opcode. Other values of the first byte are
// not defined (a stream that has one is wrong). The distance before the first
// opcode that sets one is 0, which is not valid.

#include <cstddef>
#include <cstdint>
#include <string>

namespace compress {

// Decodes the LZVN stream in in[0, inSize) into out[0, outCapacity);
// 'outSize' is the number of bytes written. The stream must end with the end
// opcode; bytes after it are ignored. Fails with a lower case reason without
// a period if the stream is cut off, has an opcode that is not defined, a
// literal or a match that goes beyond the input or the start of the output,
// or if the output does not fit ("output too large"). After a failure
// 'outSize' is the number of bytes written before it.
bool decodeLzvn(const uint8_t *in, size_t inSize, uint8_t *out,
                size_t outCapacity, size_t &outSize, std::string &error);

} // namespace compress

#endif // OSXCROSS_COMMON_FORMATS_COMPRESS_LZVN_H
