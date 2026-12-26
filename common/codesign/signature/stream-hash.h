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

#ifndef OSXCROSS_COMMON_CODESIGN_SIGNATURE_STREAM_HASH_H
#define OSXCROSS_COMMON_CODESIGN_SIGNATURE_STREAM_HASH_H

// The hashes of data that is read in pieces, so that it need not be in
// memory. All hash types are computed in one pass.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"

namespace signature {

// The size of the pieces that are read.
constexpr size_t HashPieceSize = 1 << 20;

// Fills 'buffer' with the 'size' bytes at 'offset', or returns false.
typedef std::function<bool(uint64_t offset, uint8_t *buffer, size_t size)>
    ReadFunction;

struct PageRequest {
  uint8_t hashType;
  uint64_t pageSize; // 0: the data is one page
};

// The hashes of the pages of the first 'codeLimit' bytes, as hashPages()
// computes them: hashes[i] is for requests[i]. False if 'read' fails.
bool hashPagesFrom(const ReadFunction &read, uint64_t codeLimit,
                   const std::vector<PageRequest> &requests,
                   std::vector<std::vector<util::Bytes>> &hashes);

// digests[i] is the hash of types[i] of the file, which must be a regular
// file or a link to one. Fails also if a file that is larger than a piece
// changes its size or modification time while it is read.
bool hashFile(const std::string &path, const std::vector<uint8_t> &types,
              std::vector<util::Bytes> &digests, std::string &error);

} // namespace signature

#endif // OSXCROSS_COMMON_CODESIGN_SIGNATURE_STREAM_HASH_H
