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

#ifndef OSXCROSS_COMMON_FORMATS_COMPRESS_GZIP_REFERENCE_H
#define OSXCROSS_COMMON_FORMATS_COMPRESS_GZIP_REFERENCE_H

// A second gzip decoder, for the tests and the fuzz targets that compare it
// with decodeGzipStream() (gzip.h). It is in a file of its own and uses
// libdeflate's decoder for whole buffers, which the tools do not need and
// which their programs therefore do not link: the object is only pulled from
// the library by what refers to decodeGzipReference().

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace compress {

enum GzipReferenceResult {
  GZIP_REFERENCE_OK,
  GZIP_REFERENCE_TOO_LARGE, // the output would be more than the limit
  GZIP_REFERENCE_FAILED     // 'error' says why (libdeflate only says "bad")
};

// Decodes one whole member into a buffer with libdeflate. Takes
// the members at the start of in[0, inSize) one after the other, as
// decodeGzipStream() does (at least one; another only if the next two bytes
// are the gzip magic number; other bytes after the last are ignored), and
// puts the output of all of them in 'out'. It accepts more than
// decodeGzipStream() (it does not check the header CRC, and allows
// reserved codes that a Huffman tree can assign), so only streams that both
// decode have to give the same bytes. An output of more than 'limit' bytes in
// total is GZIP_REFERENCE_TOO_LARGE.
GzipReferenceResult decodeGzipReference(const uint8_t *in, size_t inSize,
                                        size_t limit,
                                        std::vector<uint8_t> &out,
                                        std::string &error);

} // namespace compress

#endif // OSXCROSS_COMMON_FORMATS_COMPRESS_GZIP_REFERENCE_H
