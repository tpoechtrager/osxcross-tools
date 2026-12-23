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


#include "handler/pending-links.h"

#include <algorithm>

#include "handler/chunks.h"

namespace handler {

bool writePending(Context &context, const archive::Source &source,
                  const std::vector<archive::PbzxChunk> &chunks,
                  const archive::ChunkDecoder *decoder,
                  std::vector<const LinkGroup *> groups,
                  unpack::Extractor &extractor) {
  std::vector<archive::PbzxChunk> needed;
  size_t next = 0;

  std::sort(groups.begin(), groups.end(),
            [](const LinkGroup *a, const LinkGroup *b) {
              return a->dataOffset < b->dataOffset;
            });

  // The data of the files does not overlap, so one walk over the
  // chunks is enough.
  for (const LinkGroup *group : groups) {
    const uint64_t end = group->dataOffset + group->size;

    while (next < chunks.size() &&
           chunks[next].start + chunks[next].size <= group->dataOffset)
      ++next;

    for (size_t i = next; i < chunks.size() && chunks[i].start < end; ++i) {
      if (needed.empty() || needed.back().start < chunks[i].start)
        needed.push_back(chunks[i]);
    }
  }

  size_t chunk = 0, group = 0;
  uint64_t done = 0; // of the data of the current group
  bool open = false;

  if (!decodeInOrder(
          source, needed, decoder, context.request.jobs,
          [&](const std::vector<uint8_t> &data, std::string &error) {
            const uint64_t start = needed[chunk++].start;
            const uint64_t end = start + data.size();

            while (group < groups.size()) {
              const LinkGroup &current = *groups[group];
              const uint64_t offset = current.dataOffset + done;

              if (offset >= end)
                break;

              if (!open) {
                // Only the size of the first argument counts here: the
                // links of an Apple Archive have none of their own.
                unpack::Entry first = current.pending.front();
                first.size = current.size;

                if (!extractor.beginFile(first, false, current.pending,
                                         error))
                  return false;

                open = true;
              }

              const size_t part = static_cast<size_t>(std::min<uint64_t>(
                  current.size - done, end - offset));

              if (!extractor.write(data.data() + (offset - start), part,
                                   error))
                return false;

              done += part;

              if (done < current.size)
                break;

              if (!extractor.endFile(error))
                return false;

              open = false;
              done = 0;
              ++group;
            }

            return true;
          },
          context.error))
    return false;

  if (group != groups.size()) {
    context.error = "the stream ends inside the data of a hard link";
    return false;
  }

  return true;
}

bool writeRange(Context &context, const archive::Source &source,
                const std::vector<archive::PbzxChunk> &chunks,
                const archive::ChunkDecoder *decoder, uint64_t offset,
                uint64_t size) {
  std::vector<archive::PbzxChunk> needed;
  const uint64_t end = offset + size;

  for (const archive::PbzxChunk &chunk : chunks) {
    if (chunk.start < end && chunk.start + chunk.size > offset)
      needed.push_back(chunk);
  }

  size_t chunk = 0;
  uint64_t done = 0;

  if (!decodeInOrder(
          source, needed, decoder, context.request.jobs,
          [&](const std::vector<uint8_t> &data, std::string &error) {
            const uint64_t start = needed[chunk++].start;
            const uint64_t from = std::max(offset, start);
            const uint64_t to = std::min<uint64_t>(end, start + data.size());

            if (from >= to)
              return true;

            const size_t part = static_cast<size_t>(to - from);

            if (!context.output.write(data.data() + (from - start), part)) {
              error = "cannot write the output";
              return false;
            }

            done += part;
            return true;
          },
          context.error))
    return false;

  if (done != size) {
    context.error = "the stream ends inside the data of a hard link";
    return false;
  }

  return true;
}

} // namespace handler
