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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#ifndef XC_UNPACK_HANDLER_CHUNKS_H
#define XC_UNPACK_HANDLER_CHUNKS_H

// The independent chunks of a pbzx stream or the segments of an AEA file,
// decoded on several threads and taken in the order of the stream.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "common/formats/archive/chunks.h"
#include "common/formats/archive/pbzx.h"
#include "common/formats/archive/source.h"
#include "handler/handler.h"

namespace handler {

// The threads that decode: 'jobs' (-j) if it is not 0, else the processors,
// at most 8. Each holds about two chunks (stored and decoded, 16 MiB decoded
// in an Xcode), and one thread writes the output, which more decoders do not
// make faster.
unsigned decoderThreads(unsigned jobs);

// Decodes all 'chunks' of 'source' ('decoder': how, or null for pbzx) on
// decoderThreads(jobs) threads and gives each to 'take' in order. 'take'
// returns false to stop: with an empty error that is the end that the caller
// wanted, not a failure.
bool decodeInOrder(const archive::Source &source,
                   const std::vector<archive::PbzxChunk> &chunks,
                   const archive::ChunkDecoder *decoder, unsigned jobs,
                   const std::function<bool(const std::vector<uint8_t> &,
                                            std::string &)> &take,
                   std::string &error);

// "bench": decodes all 'chunks' as decodeInOrder() does with the threads of
// the request, writes nothing, and prints the time and the speed.
Status benchChunks(Context &context, const archive::Source &source,
                   const std::vector<archive::PbzxChunk> &chunks,
                   const archive::ChunkDecoder *decoder);

} // namespace handler

#endif // XC_UNPACK_HANDLER_CHUNKS_H
