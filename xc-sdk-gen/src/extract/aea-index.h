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

#ifndef XC_SDK_GEN_EXTRACT_AEA_INDEX_H
#define XC_SDK_GEN_EXTRACT_AEA_INDEX_H

// The first pass over the Apple Archive of an .aea file. It finds what
// index.h describes for an .xip, in two ways:
//
//  - the full pass decodes every segment and reads all record headers, as
//    for an .xip;
//  - the sorted pass uses that the records are sorted by the bytes of their
//    paths, so that the records below a path form one range. It decodes the
//    first record of a sample of the segments, narrows down where the ranges
//    of the SDKs and of the toolchain files that go into them begin and end,
//    and reads only the segments of these ranges. It checks the order that
//    it relies on, and says if it does not hold, so that the caller can run
//    the full pass.
//
// The segments are described as pbzx chunks and decoded by 'decoder'.

#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/archive/chunks.h"
#include "common/formats/archive/pbzx.h"
#include "common/formats/archive/source.h"
#include "extract/index.h"

namespace extract {

struct AeaIndexStats {
  AeaIndexStats() : probed(0), parsed(0) {}

  uint64_t probed; // segments decoded to read their first record
  uint64_t parsed; // segments decoded to read the headers of all records
};

enum AeaIndexResult {
  AEA_INDEX_OK,
  AEA_INDEX_UNSORTED, // the sorted pass cannot be used; 'reason' says why
  AEA_INDEX_FAILED    // 'error' says why
};

// 'time' is the time of the entries of the toolchain that are kept.
bool buildAeaIndexFull(const archive::Source &file,
                       const std::vector<archive::PbzxChunk> &chunks,
                       const archive::ChunkDecoder &decoder, unsigned threads,
                       int64_t time, Index &index, AeaIndexStats &stats,
                       std::string &error);

AeaIndexResult
buildAeaIndexSorted(const archive::Source &file,
                    const std::vector<archive::PbzxChunk> &chunks,
                    const archive::ChunkDecoder &decoder, unsigned threads,
                    int64_t time, Index &index, AeaIndexStats &stats,
                    std::string &reason, std::string &error, bool verify);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_AEA_INDEX_H
