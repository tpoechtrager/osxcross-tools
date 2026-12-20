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

#include "extract/aea-index.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>

#include "common/base/platform/platform.h"
#include "common/formats/archive/aar.h"
#include "common/formats/archive/aea.h"
#include "common/formats/compress/xz.h"
#include "extract/entry-reader.h"
#include "sdk/path.h"
#include "sdk/platforms.h"

namespace extract {

namespace {

// The distance of the segments whose first record is read first.
const size_t GridStep = 8;
// Below this many segments the sorted pass has nothing to save.
const size_t MinSortedSegments = 16;

void prepare(Index &index, const std::vector<archive::PbzxChunk> &chunks) {
  index = Index();
  index.chunks = chunks;
  index.firstHeader.assign(chunks.size(), NoHeader);
  index.masks.assign(chunks.size(), 0);
}

// Passes the entries on to the index, but ends a run at the first path that
// is not below 'until', and notes entries that are not in the order of the
// paths (the sorted pass relies on it).
class RangeHandler : public archive::CpioHandler {
public:
  explicit RangeHandler(archive::CpioHandler &inner)
      : inner(inner), unsorted(false) {}

  void begin(const std::string &limit) {
    until = limit;
    previous.clear();
  }

  bool isUnsorted() const { return unsorted; }

  Action entry(const archive::CpioEntry &e) override {
    if (!until.empty() && e.name >= until)
      return STOP;

    if (!previous.empty() && !(previous < e.name)) {
      unsorted = true;
      return STOP;
    }

    previous = e.name;
    return inner.entry(e);
  }

  bool data(const archive::CpioEntry &e, const uint8_t *bytes,
            size_t size) override {
    return inner.data(e, bytes, size);
  }

  bool entryEnd(const archive::CpioEntry &e) override {
    return inner.entryEnd(e);
  }

private:
  archive::CpioHandler &inner;
  std::string until;
  std::string previous;
  bool unsorted;
};

// Feeds the runs of chunks to a reader, each from the offset of an entry.
class ParseConsumer : public archive::ChunkConsumer {
public:
  ParseConsumer(EntryReader &reader, RangeHandler *range, IndexBuilder &builder,
                const std::vector<archive::PbzxChunk> &chunks,
                const std::vector<archive::ChunkRun> &runs,
                const std::vector<uint64_t> &starts,
                const std::vector<std::string> &limits, bool whole)
      : reader(reader), range(range), builder(builder), chunks(chunks),
        runs(runs), starts(starts), limits(limits), whole(whole), skip(0) {}

  bool beginRun(size_t run, std::string &) override {
    if (range != nullptr)
      range->begin(limits[run]);

    skip = static_cast<size_t>(starts[run] - chunks[runs[run].first].start);
    reader.start(starts[run]);
    return true;
  }

  bool chunk(size_t, size_t, const std::vector<uint8_t> &data,
             std::string &error) override {
    if (skip > data.size()) {
      error = "an entry starts beyond its segment";
      return false;
    }

    if (!reader.feed(data.data() + skip, data.size() - skip, error))
      return false;

    skip = 0;
    return !builder.hasFailed() && (range == nullptr || !range->isUnsorted());
  }

  bool endRun(size_t, std::string &error) override {
    return !whole || reader.complete(error);
  }

private:
  EntryReader &reader;
  RangeHandler *range;
  IndexBuilder &builder;
  const std::vector<archive::PbzxChunk> &chunks;
  const std::vector<archive::ChunkRun> &runs;
  const std::vector<uint64_t> &starts;
  const std::vector<std::string> &limits;
  bool whole;
  size_t skip;
};

// The first record that is read from a segment, and whether it is sure.
struct Probe {
  Probe() : done(false), partial(false), has(false), offset(0) {}

  bool done;
  bool partial;
  bool has;
  uint64_t offset;
  std::string path;
};

bool plausiblePath(const std::string &path) {
  if (path.empty() || path.size() > 4096)
    return false;

  for (size_t i = 0; i < path.size(); i++) {
    const uint8_t c = static_cast<uint8_t>(path[i]);

    if (c < 0x20 || c == 0x7f)
      return false;
  }

  return true;
}

class Capture : public archive::AarHandler {
public:
  Action entry(const archive::AarEntry &e) override {
    entries.push_back(e);
    return entries.size() >= 2 ? STOP : SKIP_DATA;
  }

  std::vector<archive::AarEntry> entries;
};

// The first record that starts in a segment: a place with the magic where
// the record and the one after it read as records (or the data of the first
// one reaches the end of the segment) with paths in order. Data of files can
// have the magic by chance, so a lone match is not trusted. A segment can
// also have no such place, for example inside a large file; or one that this
// does not recognize, which is harmless: the segment is then read as part of
// a range, and not used to find one.
bool findFirstHeader(const std::vector<uint8_t> &data, uint64_t start,
                     Probe &probe, uint64_t size) {
  size_t pos = 0;

  while (pos + 6 <= data.size()) {
    const void *hit = memchr(data.data() + pos, 'A', data.size() - pos - 3);

    if (hit == nullptr)
      return false;

    pos = static_cast<size_t>(static_cast<const uint8_t *>(hit) -
                              data.data());

    if (memcmp(data.data() + pos, "AA01", 4) == 0) {
      Capture capture;
      archive::AarReader reader(capture);
      std::string error;
      reader.start(start + pos);

      const bool valid =
          reader.feed(data.data() + pos, data.size() - pos, error);

      if (valid && !capture.entries.empty()) {
        const archive::AarEntry &first = capture.entries[0];
        const bool typeOk = first.isDirectory() || first.isRegular() ||
                            first.isSymlink();
        bool sure = false;

        if (capture.entries.size() >= 2) {
          const archive::AarEntry &second = capture.entries[1];
          sure = plausiblePath(second.path) && first.path < second.path;
        } else {
          sure = first.dataOffset + first.size >= start + size;
        }

        if (typeOk && plausiblePath(first.path) && sure) {
          probe.has = true;
          probe.offset = first.headerOffset;
          probe.path = first.path;
          return true;
        }
      }

      // A malformed record cannot become valid with more input. An
      // incomplete one can, so leave that segment for the full scan.
      if (data.size() < size && valid)
        return false;
    }

    pos++;
  }

  return false;
}

// The first entry in a segment that is not below a key.
class FirstAtOrAfter : public archive::CpioHandler {
public:
  explicit FirstAtOrAfter(const std::string &key) : key(key) {}

  Action entry(const archive::CpioEntry &e) override {
    if (e.name >= key) {
      found = e.name;
      return STOP;
    }

    return SKIP_DATA;
  }

  std::string found;

private:
  const std::string &key;
};

// The smallest string that is greater than every string with this prefix.
std::string after(std::string prefix) {
  prefix[prefix.size() - 1] = static_cast<char>(
      static_cast<uint8_t>(prefix[prefix.size() - 1]) + 1);
  return prefix;
}

struct Range {
  size_t first;
  size_t last;
  uint64_t offset;
  std::string limit;
};

class SortedBuilder {
public:
  SortedBuilder(const archive::Source &file,
                const std::vector<archive::PbzxChunk> &chunks,
                const archive::ChunkDecoder &decoder, unsigned threads,
                int64_t time, Index &index, AeaIndexStats &stats,
                std::string &reason, std::string &error, bool verify)
      : file(file), chunks(chunks), decoder(decoder), threads(threads),
        time(time), index(index), stats(stats), reason(reason), error(error),
        probes(chunks.size()), verify(verify) {}

  AeaIndexResult run();

private:
  AeaIndexResult unsorted(const std::string &text) {
    reason = text;
    return AEA_INDEX_UNSORTED;
  }

  bool readSegment(size_t segment, bool full, std::vector<uint8_t> &stored,
                   std::vector<uint8_t> &data, std::string &message);
  bool probe(const std::vector<size_t> &segments, bool full = false);
  bool narrow(const std::vector<std::string> &prefixes, bool sample);
  bool consistent() const;
  void bracket(const std::string &key, long &below, size_t &above) const;
  std::vector<size_t> gap(const std::string &key) const;
  bool firstAtOrAfter(const std::string &key, std::string &name);
  void addRanges(const std::string &prefix, std::vector<Range> &ranges) const;

  const archive::Source &file;
  const std::vector<archive::PbzxChunk> &chunks;
  const archive::ChunkDecoder &decoder;
  unsigned threads;
  int64_t time;
  Index &index;
  AeaIndexStats &stats;
  std::string &reason;
  std::string &error;
  std::vector<Probe> probes;
  bool verify;
  std::vector<uint8_t> lastSegment;
};

// If a prefix has no reliable header, the range we parse in full may
// grow. Read the ends in full for the search for top-level names.
bool SortedBuilder::readSegment(size_t segment, bool full,
                                std::vector<uint8_t> &stored,
                                std::vector<uint8_t> &data,
                                std::string &message) {
  const archive::PbzxChunk &chunk = chunks[segment];
  // A larger sample can avoid decoding several neighboring segments.
  const size_t prefix = std::min<uint64_t>(8u << 20, chunk.size / 2);
  const bool partial =
      chunk.kind == archive::AeaCompressionXz && !verify && !full &&
      !chunk.raw && segment != 0 && segment + 1 < chunks.size() &&
      chunk.size > (1u << 20);

  if (chunk.size > archive::MaxChunkSize ||
      chunk.storedSize > archive::MaxChunkSize) {
    message = "a chunk of the Content is too large";
    return false;
  }

  stored.resize(partial ? std::min<uint64_t>(chunk.storedSize, 1u << 20)
                        : chunk.storedSize);

  if (!file.read(chunk.offset, stored.data(), stored.size(), message))
    return false;

  if (partial) {
    data.resize(prefix);
    size_t written;

    if (!compress::decodeXzPrefix(stored.data(), stored.size(), data.data(),
                                  data.size(), written, message))
      return false;

    data.resize(written);
  } else {
    data.resize(static_cast<size_t>(chunk.size));

    if (!decoder.decode(chunk, stored.data(), data.data(), message))
      return false;
  }

  return true;
}

// Probes are independent. Each worker keeps its two buffers and takes
// the next segment as soon as it has saved the path of the first record.
bool SortedBuilder::probe(const std::vector<size_t> &segments, bool full) {
  std::vector<size_t> work;

  for (size_t s : segments) {
    if (!probes[s].done)
      work.push_back(s);
  }

  if (work.empty())
    return true;

  // The grid can include the last segment twice. Each result must
  // have exactly one writer.
  std::sort(work.begin(), work.end());
  work.erase(std::unique(work.begin(), work.end()), work.end());

  // Start the expensive full decodes early.
  if (verify || full) {
    std::sort(work.begin(), work.end(), [&](size_t a, size_t b) {
      return chunks[a].storedSize > chunks[b].storedSize;
    });
  }

  std::atomic<size_t> next(0);
  std::atomic<bool> failed(false);
  std::vector<platform::Thread> workers(std::min<size_t>(threads, work.size()));

  auto search = [&]() {
    std::vector<uint8_t> stored;
    std::vector<uint8_t> data;
    std::string message;

    while (!failed) {
      const size_t i = next++;

      if (i >= work.size())
        break;

      const size_t segment = work[i];

      if (!readSegment(segment, full, stored, data, message)) {
        if (!failed.exchange(true))
          error = message;

        break;
      }

      const archive::PbzxChunk &chunk = chunks[segment];
      Probe &result = probes[segment];
      result.done = true;
      result.partial = data.size() < chunk.size;
      findFirstHeader(data, chunk.start, result, chunk.size);

      // The search for the next application normally ends here.
      if (segment + 1 == chunks.size())
        lastSegment.swap(data);
    }
  };

  for (platform::Thread &worker : workers) {
    if (!worker.start(search))
      break;
  }

  workers.clear(); // joins

  if (next == 0) {
    error = "cannot start threads";
    return false;
  }

  stats.probed += work.size();
  return !failed;
}

bool SortedBuilder::narrow(const std::vector<std::string> &prefixes,
                           bool sample) {
  std::vector<size_t> wanted;

  for (const std::string &prefix : prefixes) {
    for (const std::string &key : {prefix, after(prefix)}) {
      const std::vector<size_t> part = gap(key);

      if (!sample)
        wanted.insert(wanted.end(), part.begin(), part.end());
      else if (part.size() >= 4) {
        wanted.push_back(part[part.size() / 3]);
        wanted.push_back(part[part.size() * 2 / 3]);
      }
    }
  }

  return probe(wanted);
}

// The known first records must grow with the segment number.
bool SortedBuilder::consistent() const {
  const Probe *previous = nullptr;

  for (const Probe &p : probes) {
    if (!p.done || !p.has)
      continue;

    if (previous != nullptr && !(previous->path < p.path))
      return false;

    previous = &p;
  }

  return true;
}

// 'below': the last known segment whose first record is below the key (-1 if
// none); 'above': the first known one that is not (the count if none).
void SortedBuilder::bracket(const std::string &key, long &below,
                            size_t &above) const {
  below = -1;
  above = probes.size();

  for (size_t i = 0; i < probes.size(); i++) {
    if (!probes[i].done || !probes[i].has)
      continue;

    if (probes[i].path < key)
      below = static_cast<long>(i);
    else {
      above = i;
      break;
    }
  }
}

// The segments between the two that bracket a key that were not looked at.
std::vector<size_t> SortedBuilder::gap(const std::string &key) const {
  long below;
  size_t above;
  bracket(key, below, above);
  std::vector<size_t> segments;

  for (size_t i = static_cast<size_t>(below + 1); i < above; i++) {
    if (!probes[i].done)
      segments.push_back(i);
  }

  return segments;
}

// The path of the first record that is not below 'key'; empty if there is
// none.
bool SortedBuilder::firstAtOrAfter(const std::string &key,
                                   std::string &name) {
  // Include inconclusive short probes in the search for top-level names.
  long lo;
  size_t hi;
  bracket(key, lo, hi);

  for (size_t i = static_cast<size_t>(lo + 1); i < hi; i++) {
    if (probes[i].partial && !probes[i].has)
      probes[i].done = false;
  }

  if (!probe(gap(key), /*full=*/true))
    return false;

  long below;
  size_t above;
  bracket(key, below, above);
  name.clear();

  if (below >= 0) {
    // It may come after the first record of the segment before.
    const size_t segment = static_cast<size_t>(below);
    FirstAtOrAfter handler(key);
    std::unique_ptr<EntryReader> reader = makeAarEntryReader(handler, time);
    std::vector<uint8_t> data;
    const bool last = segment + 1 == chunks.size();

    if (!last) {
      std::vector<uint8_t> stored;

      if (!readSegment(segment, /*full=*/true, stored, data, error))
        return false;

      stats.probed++;
    }

    const std::vector<uint8_t> &bytes = last ? lastSegment : data;
    const uint64_t start = probes[segment].offset;
    const size_t skip = static_cast<size_t>(start - chunks[segment].start);
    reader->start(start);

    if (!reader->feed(bytes.data() + skip, bytes.size() - skip, error))
      return false;

    if (!handler.found.empty()) {
      name = handler.found;
      return true;
    }
  }

  if (above < probes.size())
    name = probes[above].path;

  return true;
}

// The segments that hold the records below 'prefix', from the last segment
// before them whose first record is known.
void SortedBuilder::addRanges(const std::string &prefix,
                              std::vector<Range> &ranges) const {
  long below;
  size_t above;
  bracket(prefix, below, above);
  Range range;
  range.first = below < 0 ? 0 : static_cast<size_t>(below);
  range.offset = probes[range.first].offset;
  const std::string limit = after(prefix);
  bracket(limit, below, above);
  range.last = above >= probes.size() ? probes.size() - 1 : above;
  range.limit = limit;
  ranges.push_back(range);
}

AeaIndexResult SortedBuilder::run() {
  const size_t count = chunks.size();

  if (count < MinSortedSegments)
    return unsorted("too few segments to save anything");

  prepare(index, chunks);
  std::vector<size_t> grid;

  for (size_t s = 0; s < count; s += GridStep)
    grid.push_back(s);

  grid.push_back(count - 1);

  if (!probe(grid))
    return AEA_INDEX_FAILED;

  if (!probes[0].has || probes[0].offset != 0)
    return unsorted("the first segment does not start with a record");

  if (!consistent())
    return unsorted("the records are not sorted by path");

  // The applications: the top-level names that Xcode*.app match. Every
  // name is skipped with all that is below it.
  std::vector<std::string> apps;
  std::string name = probes[0].path;

  for (int guard = 0; guard < 64 && !name.empty(); guard++) {
    const std::string top = name.substr(0, name.find('/'));

    if (sdk::isAppName(top))
      apps.push_back(top);

    if (!firstAtOrAfter(after(top), name))
      return AEA_INDEX_FAILED;

    if (!consistent())
      return unsorted("the records are not sorted by path");
  }

  std::vector<uint8_t>().swap(lastSegment);

  // The prefixes: the SDKs of the platforms and the files of the toolchain
  // that go into them.
  std::vector<std::string> prefixes;

  for (const std::string &app : apps) {
    const std::string developer = app + "/Contents/Developer/";

    for (const sdk::PlatformName &platform : sdk::platformNames())
      prefixes.push_back(developer + "Platforms/" + platform.directory +
                         ".platform/Developer/SDKs/");

    const std::string usr =
        developer + "Toolchains/XcodeDefault.xctoolchain/usr/";
    prefixes.push_back(usr + "include/c++/v1");
    prefixes.push_back(usr + "lib/c++/v1");
    prefixes.push_back(usr + "share/man");
  }

  std::sort(prefixes.begin(), prefixes.end());

  // With checksums each probe costs a full decode. Split wide gaps
  // into thirds in parallel before filling the remaining gaps.
  if (verify) {
    if (!narrow(prefixes, /*sample=*/true))
      return AEA_INDEX_FAILED;

    if (!consistent())
      return unsorted("the records are not sorted by path");
  }

  if (!narrow(prefixes, /*sample=*/false))
    return AEA_INDEX_FAILED;

  if (!consistent())
    return unsorted("the records are not sorted by path");

  std::vector<Range> ranges;

  for (const std::string &prefix : prefixes)
    addRanges(prefix, ranges);

  std::sort(ranges.begin(), ranges.end(),
            [](const Range &a, const Range &b) { return a.first < b.first; });
  std::vector<Range> merged;

  for (const Range &range : ranges) {
    if (!merged.empty() && range.first <= merged.back().last) {
      merged.back().last = std::max(merged.back().last, range.last);
      merged.back().limit = std::max(merged.back().limit, range.limit);
    } else {
      merged.push_back(range);
    }
  }

  std::vector<archive::ChunkRun> runs;
  std::vector<uint64_t> starts;
  std::vector<std::string> limits;

  for (const Range &range : merged) {
    runs.push_back(archive::ChunkRun(range.first, range.last));
    starts.push_back(range.offset);
    limits.push_back(range.limit);
  }

  IndexBuilder builder(index, error);
  RangeHandler range(builder.handler());
  std::unique_ptr<EntryReader> reader =
      makeAarEntryReader(range, time);
  ParseConsumer consumer(*reader, &range, builder, chunks, runs, starts,
                         limits, false);
  archive::ChunkStats chunkStats;
  std::string reasonText;
  const bool ok =
      archive::decodeChunks(file, chunks, runs, threads, consumer, chunkStats,
                            reasonText, nullptr, &decoder);
  stats.parsed += chunkStats.chunks;

  if (range.isUnsorted())
    return unsorted("the records are not sorted by path");

  if (!ok) {
    if (!builder.hasFailed())
      error = reasonText;

    return AEA_INDEX_FAILED;
  }

  // The applications that the ranges did not show.
  for (const std::string &app : apps) {
    if (std::find(index.apps.begin(), index.apps.end(), app) ==
        index.apps.end())
      index.apps.push_back(app);
  }

  std::sort(index.apps.begin(), index.apps.end());
  index.sortedByName = false;
  return AEA_INDEX_OK;
}

} // unnamed namespace

bool buildAeaIndexFull(const archive::Source &file,
                       const std::vector<archive::PbzxChunk> &chunks,
                       const archive::ChunkDecoder &decoder, unsigned threads,
                       int64_t time, Index &index, AeaIndexStats &stats,
                       std::string &error) {
  prepare(index, chunks);

  if (chunks.empty()) {
    error = "the archive has no segments";
    return false;
  }

  IndexBuilder builder(index, error);
  std::unique_ptr<EntryReader> reader =
      makeAarEntryReader(builder.handler(), time);
  std::vector<archive::ChunkRun> runs(1,
                                      archive::ChunkRun(0, chunks.size() - 1));
  std::vector<uint64_t> starts(1, 0);
  std::vector<std::string> limits(1);
  ParseConsumer consumer(*reader, nullptr, builder, chunks, runs, starts,
                         limits, true);
  archive::ChunkStats chunkStats;
  std::string reason;
  const bool ok = archive::decodeChunks(file, chunks, runs, threads, consumer,
                                        chunkStats, reason, nullptr, &decoder);
  stats.parsed += chunkStats.chunks;
  index.sortedByName = false;

  // A failure that the handler found has its own message.
  if (!ok && !builder.hasFailed())
    error = reason;

  return ok;
}

AeaIndexResult
buildAeaIndexSorted(const archive::Source &file,
                    const std::vector<archive::PbzxChunk> &chunks,
                    const archive::ChunkDecoder &decoder, unsigned threads,
                    int64_t time, Index &index, AeaIndexStats &stats,
                    std::string &reason, std::string &error, bool verify) {
  SortedBuilder builder(file, chunks, decoder, threads, time, index, stats,
                        reason, error, verify);
  return builder.run();
}

} // namespace extract
