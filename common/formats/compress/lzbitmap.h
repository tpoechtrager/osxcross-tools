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

#ifndef OSXCROSS_COMMON_FORMATS_COMPRESS_LZBITMAP_H
#define OSXCROSS_COMMON_FORMATS_COMPRESS_LZBITMAP_H

// A decoder for LZBITMAP, the compression of Apple that HFS+ and APFS use for
// decmpfs types 13 and 14. It is our own code with no code of Apple's library.
// The format was learned from libzbitmap (https://github.com/eafer/libzbitmap,
// see the license below) and checked against streams that Apple's
// libcompression writes (COMPRESSION_LZBITMAP, macOS 27).
//
// A stream is "ZBM\x09" and chunks. A chunk starts with its length (with the
// header) and the number of bytes that it decodes to, both 24 bits
// little-endian. The stream ends with a chunk of length 6 that decodes to
// nothing. Apple writes chunks that decode to 32 KiB, the last to less.
//
// A chunk whose length is 6 more than what it decodes to holds those bytes as
// they are. Every other chunk has three more 24 bit numbers, the offsets
// (from the start of the chunk) of the periods, the bitmaps and the tokens,
// in this order and after the literal bytes at offset 15. The last 17 bytes
// are a table of 12 entries of 10 bits (a bitmap, then 0, 1 or 2: the size of
// a period) and 2 bytes of 0.
//
// The output is made in groups of 8 bytes (the last group may be shorter).
// Bit i of the bitmap of a group tells that byte i is the next literal byte;
// else it is the byte 'period' bytes back, which may be in an earlier chunk.
// The period is 8 at the start of a chunk and stays until a group reads
// another one. The tokens are 4 bits, the low half of a byte first. Token 0,
// 1 or 2 takes the next byte of the bitmaps and then reads that many bytes of
// period; tokens 3 to 14 take an entry of the table. A token 15 after a token
// (only if more than 8 bytes are left) starts a repeat count: 4 plus the sum
// of the tokens that follow, up to and with the first that is not 15. A count
// may go beyond the end of the chunk.
//
// libzbitmap is under this license:
//
//   Copyright (c) 2022 Corellium LLC
//
//   Permission is hereby granted, free of charge, to any person obtaining a
//   copy of this software and associated documentation files (the
//   "Software"), to deal in the Software without restriction, including
//   without limitation the rights to use, copy, modify, merge, publish,
//   distribute, sublicense, and/or sell copies of the Software, and to permit
//   persons to whom the Software is furnished to do so, subject to the
//   following conditions:
//
//   The above copyright notice and this permission notice shall be included
//   in all copies or substantial portions of the Software.
//
//   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
//   OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
//   MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN
//   NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
//   DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
//   OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE
//   USE OR OTHER DEALINGS IN THE SOFTWARE.

#include <cstddef>
#include <cstdint>
#include <string>

namespace compress {

// Decodes the LZBITMAP stream in in[0, inSize) into out[0, outCapacity);
// 'outSize' is the number of bytes written. The stream must have the end
// chunk; bytes after it are ignored. Fails with a lower case reason without a
// period if the stream is cut off or damaged, or if the output does not fit
// ("output too large"). A chunk whose literal bytes or periods are not used up
// exactly is damaged; bitmaps may be left over, as Apple writes some chunks.
// After a failure 'outSize' is the number of
// bytes of the chunks before the failing one, and 'out' may have more.
bool decodeLzbitmap(const uint8_t *in, size_t inSize, uint8_t *out,
                    size_t outCapacity, size_t &outSize, std::string &error);

} // namespace compress

#endif // OSXCROSS_COMMON_FORMATS_COMPRESS_LZBITMAP_H
