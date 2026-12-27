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

#include "common/formats/image/udif-writer.h"

#include <algorithm>
#include <cstring>

#include "common/base/plist/plist.h"
#include "common/base/udif/trailer.h"
#include "common/base/util/bytes.h"
#include "common/base/util/ordered-pool.h"
#include "common/formats/compress/bzip2.h"
#include "common/formats/compress/lzfse.h"
#include "common/formats/compress/xz.h"
#include "common/formats/compress/zlib.h"
#include "common/formats/image/udif-checksum.h"
#include "common/formats/image/udif.h"

namespace image {

namespace {

// The sectors of a compressed block, as in Apple's images.
const uint64_t ChunkSectors = 2048;
// The reader refuses a property list above 64 MiB; a block table has 40 bytes
// for each block, 54 as base64.
const uint64_t MaxPlistSize = 64u << 20;
const uint64_t MaxChunks = MaxPlistSize / 60;
// "buffers needed", as in Apple's tables.
const uint32_t BuffersNeeded = 0x808;

struct Chunk {
  uint32_t type;
  uint32_t part;
  uint64_t sector; // from the start of the part
  uint64_t sectors;
  uint64_t offset; // in the data fork
  uint64_t length;
};

// Reads and compresses one chunk.
class ChunkJob : public util::OrderedJob {
public:
  ChunkJob(const archive::Source &source, const Chunk &chunk,
           const UdifWriterOptions &options)
      : source(source), offset(chunk.sector * SectorSize),
        size(static_cast<size_t>(chunk.sectors * SectorSize)),
        compression(options.compression), level(options.level),
        type(UDIF_RAW) {}

  void run() override {
    data.resize(size);

    if (!source.read(offset, data.data(), size, error))
      return;

    if (std::all_of(data.begin(), data.end(),
                    [](uint8_t byte) { return byte == 0; })) {
      type = UDIF_ZERO;
      return;
    }

    const bool hasLevels = compression == UDIF_ZLIB || compression == UDIF_LZMA;

    if (compression == UDIF_RAW || (hasLevels && level == 0))
      return;

    bool ok;

    if (compression == UDIF_ZLIB)
      ok = compress::encodeZlib(level, data.data(), size, stored, error);
    else if (compression == UDIF_BZIP2)
      ok = compress::encodeBzip2(9, data.data(), size, stored, error);
    else if (compression == UDIF_LZMA)
      ok = compress::encodeXz(level, data.data(), size, stored, error);
    else
      ok = compress::encodeLzfse(data.data(), size, stored, error);

    if (ok && stored.size() < size)
      type = compression;
    else
      stored.clear();
  }

  const archive::Source &source;
  uint64_t offset;
  size_t size;
  uint32_t compression;
  int level;
  uint32_t type;
  std::vector<uint8_t> data;   // the decoded bytes
  std::vector<uint8_t> stored; // the compressed bytes, for a compressed type
  std::string error;
};

// The chunks of the parts, "ignore" chunks for what is free.
bool listChunks(const Disk &disk, std::vector<Chunk> &chunks,
                std::string &error) {
  for (size_t p = 0; p < disk.parts.size(); ++p) {
    const DiskPart &part = disk.parts[p];
    const uint64_t sectors = part.contents->size() / SectorSize;
    const auto add = [&](uint32_t type, uint64_t first, uint64_t count) {
      const Chunk chunk = {type, static_cast<uint32_t>(p), first, count, 0, 0};
      chunks.push_back(chunk);
    };
    const auto addData = [&](uint64_t first, uint64_t end) {
      for (; first < end && chunks.size() <= MaxChunks; first += ChunkSectors)
        add(UDIF_RAW, first, std::min(ChunkSectors, end - first));
    };
    uint64_t next = 0;

    for (const ByteRange &range : part.freeRanges) {
      const uint64_t begin = (range.begin + SectorSize - 1) / SectorSize;
      const uint64_t end = std::min(range.end / SectorSize, sectors);

      if (begin >= end || begin < next)
        continue;

      addData(next, begin);
      add(UDIF_IGNORE, begin, end - begin);
      next = end;
    }

    addData(next, sectors);
  }

  if (chunks.size() > MaxChunks) {
    error = "the disk is too large for a disk image";
    return false;
  }

  return true;
}

// The block table of a part, the "mish" block.
std::string makeTable(const DiskPart &part, uint32_t index,
                      const std::vector<Chunk> &chunks, size_t first,
                      size_t end, uint32_t checksum, uint64_t dataEnd) {
  const uint64_t sectors = part.contents->size() / SectorSize;
  std::vector<uint8_t> table = {'m', 'i', 's', 'h'};
  util::appendBE32(table, 1);
  util::appendBE64(table, part.sector);
  util::appendBE64(table, sectors);
  util::appendBE64(table, 0); // the offset of the data
  util::appendBE32(table, BuffersNeeded);
  util::appendBE32(table, index);
  table.resize(table.size() + 24);
  util::appendBE32(table, udif::ChecksumCRC32);
  util::appendBE32(table, 32);
  util::appendBE32(table, checksum);
  table.resize(table.size() + 124);
  util::appendBE32(table, static_cast<uint32_t>(end - first + 1));

  const auto append = [&table](uint32_t type, uint64_t sector,
                               uint64_t count, uint64_t offset,
                               uint64_t length) {
    util::appendBE32(table, type);
    util::appendBE32(table, 0);
    util::appendBE64(table, sector);
    util::appendBE64(table, count);
    util::appendBE64(table, offset);
    util::appendBE64(table, length);
  };

  for (size_t i = first; i < end; ++i)
    append(chunks[i].type, chunks[i].sector, chunks[i].sectors,
           chunks[i].offset, chunks[i].length);

  append(UDIF_END, sectors, 0, dataEnd, 0);
  return util::toString(table);
}

class UdifWriter {
public:
  UdifWriter(const Disk &disk, const UdifWriterOptions &options,
             compress::Sink &output, std::string &error)
      : disk(disk), options(options), output(output), error(error),
        written(0), done(0) {}

  bool run() {
    if (options.compression != UDIF_RAW && options.compression != UDIF_ZLIB &&
        options.compression != UDIF_BZIP2 &&
        options.compression != UDIF_LZMA &&
        options.compression != UDIF_LZFSE) {
      error = "unknown compression of a disk image";
      return false;
    }

    if (!listChunks(disk, chunks, error) || !writeChunks())
      return false;

    return writeEnd();
  }

private:
  bool write(const uint8_t *data, size_t size) {
    if (output.write(data, size)) {
      written += size;
      return true;
    }

    error = "cannot write the disk image";
    return false;
  }

  // Compresses the chunks and writes them in order; the checksums of the
  // parts are those of the decoded bytes of the chunks that are not ignored.
  bool writeChunks() {
    const unsigned threads = std::max(options.threads, 1u);
    util::OrderedPool pool(threads, 2 * static_cast<size_t>(threads) + 2);

    if (pool.getThreadCount() == 0) {
      error = "cannot start a thread";
      return false;
    }

    checksums.assign(disk.parts.size(), 0);
    size_t submitted = 0;
    size_t inPool = 0;
    uint64_t total = 0;

    for (const Chunk &chunk : chunks)
      total += chunk.sectors * SectorSize;

    for (size_t i = 0; i < chunks.size(); ++i) {
      Chunk &chunk = chunks[i];
      chunk.offset = written;

      if (chunk.type != UDIF_IGNORE) {
        // Keep the pool full; submit() blocks only when it is.
        for (; submitted < chunks.size() &&
               inPool < 2 * static_cast<size_t>(threads) + 2;
             ++submitted) {
          if (chunks[submitted].type == UDIF_IGNORE)
            continue;

          const DiskPart &part = disk.parts[chunks[submitted].part];

          if (!pool.submit(std::unique_ptr<util::OrderedJob>(new ChunkJob(
                  *part.contents, chunks[submitted], options)))) {
            error = "cannot submit a job";
            return false;
          }

          ++inPool;
        }

        const std::unique_ptr<util::OrderedJob> result = pool.take();
        ChunkJob *job = static_cast<ChunkJob *>(result.get());
        --inPool;

        if (!job || !job->error.empty()) {
          error = job ? job->error : "cannot get a block";
          return false;
        }

        uint32_t &checksum = checksums[chunk.part];
        checksum = compress::crc32(checksum, job->data.data(), job->size);
        chunk.type = job->type;
        chunk.length = job->type == UDIF_ZERO ? 0
                       : job->type == UDIF_RAW ? job->size
                                               : job->stored.size();
        const std::vector<uint8_t> &out =
            job->type == UDIF_RAW ? job->data : job->stored;

        if (chunk.length > 0 && !write(out.data(), out.size()))
          return false;
      }

      done += chunk.sectors * SectorSize;

      if (options.progress)
        options.progress(done, total);
    }

    return true;
  }

  // The property list and the trailer.
  bool writeEnd() {
    const uint64_t dataLength = written;
    plist::Value list = plist::makeArray();
    size_t first = 0;

    for (size_t p = 0; p < disk.parts.size(); ++p) {
      size_t end = first;

      while (end < chunks.size() && chunks[end].part == p)
        ++end;

      const DiskPart &part = disk.parts[p];
      plist::Value entry = plist::makeDict();
      entry.set("Attributes", plist::makeString("0x0050"));
      entry.set("CFName", plist::makeString(part.name));
      entry.set("Data", plist::makeData(makeTable(
                            part, static_cast<uint32_t>(p), chunks, first,
                            end, checksums[p], dataLength)));
      entry.set("ID", plist::makeString(std::to_string(part.id)));
      entry.set("Name", plist::makeString(part.name));
      list.append(entry);
      first = end;
    }

    plist::Value fork = plist::makeDict();
    fork.set("blkx", list);
    plist::Value root = plist::makeDict();
    root.set("resource-fork", fork);
    const std::string xml = plist::writeXML(root);

    if (xml.size() > MaxPlistSize) {
      error = "the disk is too large for a disk image";
      return false;
    }

    uint8_t trailer[udif::TrailerSize];
    udif::initialize(trailer);
    udif::setDataForkLength(trailer, dataLength);
    udif::setXmlOffset(trailer, dataLength);
    udif::setXmlLength(trailer, xml.size());
    udif::setChecksumCRC32(trailer, udif::MasterChecksumField,
                           getMasterChecksum(checksums));
    udif::setImageVariant(trailer, disk.partitioned ? 1 : 2);
    udif::setSectorCount(trailer, disk.sectors);
    return write(reinterpret_cast<const uint8_t *>(xml.data()), xml.size()) &&
           write(trailer, sizeof(trailer));
  }

  const Disk &disk;
  const UdifWriterOptions &options;
  compress::Sink &output;
  std::string &error;
  std::vector<Chunk> chunks;
  std::vector<uint32_t> checksums; // of the parts
  uint64_t written;
  uint64_t done;
};

} // unnamed namespace

bool writeUdif(const Disk &disk, const UdifWriterOptions &options,
               compress::Sink &output, std::string &error) {
  return UdifWriter(disk, options, output, error).run();
}

} // namespace image
