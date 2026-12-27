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
#include <vector>

#include "common/formats/compress/sink.h"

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
// 'used', if not null, gets the number of bytes of the stream on ZLIB_OK.
// ZLIB_TOO_LARGE sets 'error' to "decompressed data is too large". Cut-off
// data can give this too, because libdeflate then decodes the missing end as
// zero bits, which may produce more output than the buffer holds.
ZlibResult decodeZlib(const uint8_t *in, size_t inSize, uint8_t *out,
                      size_t outCapacity, size_t &outSize,
                      std::string &error, size_t *used = nullptr);

// Like decodeZlib() for a deflate stream without the header and checksum of
// zlib (RFC 1951).
ZlibResult decodeDeflate(const uint8_t *in, size_t inSize, uint8_t *out,
                         size_t outCapacity, size_t &outSize,
                         std::string &error, size_t *used = nullptr);

// Compresses data[0, size) into one zlib stream (RFC 1950) with the header
// 78 DA and the Adler-32 of the data, at libdeflate's 'level' (1 to 12). The
// deflate data is made by libdeflate_deflate_compress() and framed here,
// because the pinned libdeflate does not build its zlib_compress.c. The
// bytes are those of libdeflate, not of zlib. The whole data and the whole
// output are in memory.
bool encodeZlib(int level, const uint8_t *data, size_t size,
                std::vector<uint8_t> &out, std::string &error);

// The same as encodeZlib(), as a raw deflate stream (RFC 1951) without a
// header and checksum, as ZIP entries have it.
bool encodeDeflate(int level, const uint8_t *data, size_t size,
                   std::vector<uint8_t> &out, std::string &error);

// The CRC-32 of gzip and zlib's crc32() (IEEE 802.3, reflected) of
// data[0, size), continuing from 'crc', which is 0 at the start.
uint32_t crc32(uint32_t crc, const uint8_t *data, size_t size);

// crc32() continued over 'length' zero bytes, computed without them.
uint32_t crc32Zeros(uint32_t crc, uint64_t length);

// Decodes one zlib stream of any size in pieces, like decodeGzipStream() does
// for gzip (same buffers and the same Huffman code checks; it is implemented
// in gzip.cpp, which has the inflater). The Adler-32 is checked. The output
// goes to 'output' in pieces of at most 64 KiB, so data that was written
// before an error is not taken back. Bytes after the end of the stream are
// ignored. Fails with a lower case reason without a period for a wrong
// header, corrupt, cut-off data or a wrong checksum, and for an input or
// output that fails.
bool decodeZlibStream(StreamInput &input, Sink &output, std::string &error);

} // namespace compress

#endif // OSXCROSS_COMMON_FORMATS_COMPRESS_ZLIB_H
