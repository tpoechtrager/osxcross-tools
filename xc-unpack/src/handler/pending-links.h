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


#ifndef XC_UNPACK_HANDLER_PENDING_LINKS_H
#define XC_UNPACK_HANDLER_PENDING_LINKS_H

// Hard links without data whose file was not written: the data is decoded a
// second time, after the first pass, from the chunks that hold it (.xip, odc
// in pbzx, Apple Archive).

#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/archive/chunks.h"
#include "common/formats/archive/pbzx.h"
#include "common/formats/archive/source.h"
#include "common/formats/extract/extractor.h"
#include "handler/handler.h"

namespace handler {

// A file with several links, by the one that has the data.
struct LinkGroup {
  LinkGroup() : written(false), dataOffset(0), size(0) {}

  std::string path;
  bool written;        // the file was written, so that it can be linked to
  // The first file of the group that was written: what later paths are linked
  // to. Its path is empty before that.
  unpack::Entry file;
  uint64_t dataOffset; // of the data in the decoded stream
  uint64_t size;
  // The selected links that still need the data.
  std::vector<unpack::Entry> pending;
};

// Writes the pending links of the groups. Decodes only the chunks of 'source'
// that hold their data, each once ('decoder' as for decodeInOrder()). False
// with the reason in the context.
bool writePending(Context &context, const archive::Source &source,
                  const std::vector<archive::PbzxChunk> &chunks,
                  const archive::ChunkDecoder *decoder,
                  std::vector<const LinkGroup *> groups,
                  unpack::Extractor &extractor);

// Writes 'size' bytes at 'offset' of the decoded stream to the output, as
// writePending() reads them. False with the reason in the context.
bool writeRange(Context &context, const archive::Source &source,
                const std::vector<archive::PbzxChunk> &chunks,
                const archive::ChunkDecoder *decoder, uint64_t offset,
                uint64_t size);

} // namespace handler

#endif // XC_UNPACK_HANDLER_PENDING_LINKS_H
