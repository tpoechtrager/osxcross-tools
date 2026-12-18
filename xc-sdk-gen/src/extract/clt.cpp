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
#include "extract/clt.h"

#include <algorithm>
#include <cstring>
#include <memory>

#include "archive/cpio.h"
#include "archive/pbzx.h"
#include "archive/xar.h"
#include "common/util/bytes.h"
#include "common/util/sha.h"
#include "compress/inflate.h"
#include "extract/entry-reader.h"
#include "extract/plan-run.h"
#include "image/hfsplus.h"
#include "image/partitions.h"
#include "image/udif.h"
#include "sdk/path.h"
#include "sdk/platforms.h"

namespace extract {

namespace {

const char *const NoSdkText =
    "this Command Line Tools image has no SDK: it installs its headers into "
    "/usr and /System/Library/Frameworks. Use the Command Line Tools of Xcode "
    "8.3 (macOS 10.12) or later, or a full Xcode";

// What the payload of a package holds, by the first entries of its cpio
// archive (which start with the directory chain of its content).
enum PayloadKind {
  PAYLOAD_OTHER,
  PAYLOAD_SDK,       // Library/Developer/CommandLineTools/SDKs
  PAYLOAD_EXECUTABLES // Library/Developer/CommandLineTools/ without SDKs
};

enum PayloadFormat { FORMAT_OTHER, FORMAT_PBZX, FORMAT_GZIP };

const std::string Root = "Library/Developer/CommandLineTools/";

bool startsWith(const std::string &text, const std::string &prefix) {
  return text.compare(0, prefix.size(), prefix) == 0;
}

bool endsWith(const std::string &text, const std::string &suffix) {
  return text.size() >= suffix.size() &&
         text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// The disk image, its partition and the volume in it (as in dmg.cpp).
struct Disk {
  explicit Disk(uint64_t cacheBytes) : udif(cacheBytes) {}

  bool open(const archive::Source &file, std::string &error) {
    if (!udif.open(file, error))
      return false;

    std::vector<image::Partition> partitions;

    if (!image::readPartitions(udif, partitions, error))
      return false;

    std::string reason;

    for (const image::Partition &partition : partitions) {
      slice.reset(new archive::SliceSource(udif, partition.offset,
                                           partition.size));

      if (volume.open(*slice, reason))
        return true;
    }

    error = "no HFS+ volume in the disk image (" + reason + ")";
    return false;
  }

  image::UdifImage udif;
  std::unique_ptr<archive::SliceSource> slice;
  image::HfsVolume volume;
};

// The installer packages in the root of the volume and the directories in it.
class FindPackages : public image::HfsVisitor {
public:
  FindPackages() : hasXcode(false) {}

  Action entry(const image::HfsEntry &e) override {
    size_t depth = 1;

    for (char c : e.path) {
      if (c == '/')
        depth++;
    }

    const std::string name = e.path.substr(e.path.rfind('/') + 1);

    if (e.type == image::HfsEntry::DIRECTORY) {
      if (depth == 1 && sdk::isAppName(name))
        hasXcode = true;

      return depth >= 3 ? SKIP : CONTINUE;
    }

    if (e.type != image::HfsEntry::FILE || depth > 3)
      return CONTINUE;

    if (startsWith(name, "Command Line Tools") && depth <= 2 &&
        (endsWith(name, ".pkg") || endsWith(name, ".mpkg")))
      packages.push_back(e);

    return CONTINUE;
  }

  bool hasXcode;
  std::vector<image::HfsEntry> packages;
};

// A file of the volume as a source.
class HfsFileSource : public archive::Source {
public:
  HfsFileSource(const image::HfsVolume &volume, const image::HfsEntry &entry)
      : volume(volume), entry(entry) {}

  uint64_t size() const override { return entry.size; }

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override {
    if (offset > entry.size || size > entry.size - offset) {
      error = "a read beyond the end of " + entry.path;
      return false;
    }

    return size == 0 ||
           volume.readFile(entry, offset, buffer, size, error);
  }

private:
  const image::HfsVolume &volume;
  image::HfsEntry entry;
};

// Library/Developer/CommandLineTools/SDKs/<sdk>/... becomes the path of an
// SDK of macOS in an Xcode, and the libc++ headers of the tools the path in the
// toolchain, so that the index and the router, which know the Xcode, take
// them. Everything else is left out. Hard links carry their data in every
// link here, so they are plain files.
class CltMapper : public EntryMapper {
public:
  bool map(archive::CpioEntry &e) const override {
    const std::string path = sdk::stripDotSlash(e.name);

    if (!startsWith(path, Root))
      return false;

    const std::string rest = path.substr(Root.size());
    static const std::string Dev = "Xcode.app/Contents/Developer/";

    if (startsWith(rest, "SDKs/")) {
      e.name = Dev + "Platforms/MacOSX.platform/Developer/" + rest;
    } else if (rest == "usr/include/c++/v1" ||
               startsWith(rest, "usr/include/c++/v1/")) {
      e.name = Dev + "Toolchains/XcodeDefault.xctoolchain/" + rest;
    } else {
      return false;
    }

    e.nlink = 1;
    return true;
  }
};

struct Payload {
  Payload()
      : offset(0), length(0), kind(PAYLOAD_OTHER), format(FORMAT_OTHER),
        first(0), last(0) {}

  std::string package; // the path of the package in the table
  uint64_t offset;     // of the Payload in the package file
  uint64_t length;
  std::string checksum; // SHA-1, as the table says
  PayloadKind kind;
  PayloadFormat format;
  size_t first; // the chunks of an SDK payload, in the index
  size_t last;
};

// Collects the names of the first entries.
class FirstNames : public archive::CpioHandler {
public:
  Action entry(const archive::CpioEntry &e) override {
    names.push_back(sdk::stripDotSlash(e.name));
    return names.size() >= 24 ? STOP : SKIP_DATA;
  }

  std::vector<std::string> names;
};

PayloadKind kindOf(const std::vector<std::string> &names) {
  for (const std::string &name : names) {
    if (startsWith(name, Root + "SDKs"))
      return PAYLOAD_SDK;
  }

  // The chain of directories ends with a few entries of the tools themselves.
  for (const std::string &name : names) {
    if (startsWith(name, Root))
      return PAYLOAD_EXECUTABLES;
  }

  return PAYLOAD_OTHER;
}

// What a gzip file holds first: the header is skipped, and up to 'limit'
// bytes of the deflate data are decoded.
bool gunzipStart(const std::vector<uint8_t> &in, std::vector<uint8_t> &out,
                 size_t limit) {
  if (in.size() < 10 || in[0] != 0x1f || in[1] != 0x8b || in[2] != 8)
    return false;

  const uint8_t flags = in[3];
  size_t pos = 10;

  if (flags & 4) {
    if (pos + 2 > in.size())
      return false;

    pos += 2 + util::readLE16(in.data() + pos);
  }

  for (uint8_t bit : {uint8_t(8), uint8_t(16)}) {
    if (flags & bit) {
      while (pos < in.size() && in[pos] != 0)
        pos++;

      pos++;
    }
  }

  if (flags & 2)
    pos += 2;

  if (pos >= in.size())
    return false;

  compress::Inflater inflater(compress::Inflater::RAW);
  out.resize(limit);
  size_t inSize = in.size() - pos;
  size_t outSize = limit;
  compress::Inflater::Status status =
      inflater.inflate(in.data() + pos, inSize, out.data(), outSize);
  out.resize(outSize);
  return status != compress::Inflater::FAILED;
}

// Reads the start of a payload and says what it is.
void probePayload(const archive::Source &pkg, Payload &payload) {
  std::string error;
  std::vector<uint8_t> head(
      static_cast<size_t>(std::min<uint64_t>(payload.length, 16)));

  if (head.size() < 4 || !pkg.read(payload.offset, head.data(), head.size(),
                                   error))
    return;

  std::vector<uint8_t> data;

  if (memcmp(head.data(), "pbzx", 4) == 0 && head.size() >= 16) {
    payload.format = FORMAT_PBZX;
    uint8_t header[16];

    if (payload.length < 28 ||
        !pkg.read(payload.offset + 12, header, 16, error))
      return;

    const uint64_t size = util::readBE64(header);
    const uint64_t stored = util::readBE64(header + 8);

    if (size == 0 || size > (64u << 20) || stored == 0 ||
        stored > payload.length - 28)
      return;

    archive::PbzxChunk chunk;
    chunk.offset = payload.offset + 28;
    chunk.storedSize = stored;
    chunk.size = size;
    chunk.raw = size == stored;
    std::vector<uint8_t> in(static_cast<size_t>(stored));
    data.resize(static_cast<size_t>(size));

    if (!pkg.read(chunk.offset, in.data(), in.size(), error) ||
        !archive::decodePbzxChunk(chunk, in.data(), data.data(), error))
      return;
  } else if (head[0] == 0x1f && head[1] == 0x8b) {
    payload.format = FORMAT_GZIP;
    std::vector<uint8_t> in(
        static_cast<size_t>(std::min<uint64_t>(payload.length, 64 << 10)));

    if (!pkg.read(payload.offset, in.data(), in.size(), error) ||
        !gunzipStart(in, data, 64 << 10))
      return;
  } else {
    return;
  }

  FirstNames names;
  archive::CpioReader reader(names);
  reader.start(0);
  // An error in a cut-off entry does not matter: the names so far do.
  reader.feed(data.data(), data.size(), error);
  payload.kind = kindOf(names.names);
}

// The SHA-1 of the stored payload against the table of the package.
bool checkChecksum(const archive::Source &pkg, const Payload &payload,
                   std::string &error) {
  if (payload.checksum.size() != 40)
    return true;

  util::Sha1 sha;
  std::vector<uint8_t> buffer(4u << 20);

  for (uint64_t done = 0; done < payload.length;) {
    const size_t size = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), payload.length - done));

    if (!pkg.read(payload.offset + done, buffer.data(), size, error))
      return false;

    sha.update(buffer.data(), size);
    done += size;
  }

  uint8_t digest[util::Sha1::DigestSize];
  sha.finish(digest);
  static const char Digits[] = "0123456789abcdef";
  std::string hex;

  for (uint8_t b : digest) {
    hex += Digits[b >> 4];
    hex += Digits[b & 15];
  }

  if (hex != payload.checksum) {
    error = "the checksum of " + payload.package + " is wrong";
    return false;
  }

  return true;
}

// Feeds the chunks of the runs to a reader, each run from the start of its
// first chunk (a payload begins with a cpio header).
class StreamConsumer : public ChunkConsumer {
public:
  StreamConsumer(EntryReader &reader, IndexBuilder &builder,
                 const std::vector<archive::PbzxChunk> &chunks,
                 const std::vector<ChunkRun> &runs)
      : reader(reader), builder(builder), chunks(chunks), runs(runs) {}

  bool beginRun(size_t run, std::string &) override {
    reader.start(chunks[runs[run].first].start);
    return true;
  }

  bool chunk(size_t, size_t, const std::vector<uint8_t> &data,
             std::string &error) override {
    return reader.feed(data.data(), data.size(), error) &&
           !builder.hasFailed();
  }

  bool endRun(size_t, std::string &error) override {
    return reader.complete(error);
  }

private:
  EntryReader &reader;
  IndexBuilder &builder;
  const std::vector<archive::PbzxChunk> &chunks;
  const std::vector<ChunkRun> &runs;
};

class CltWriter : public SdkWriter {
public:
  CltWriter(const FileSource &file, const archive::Source &pkg,
            const Index &index, const EntryMapper &mapper)
      : file(file), pkg(pkg), index(index), mapper(mapper), stats(),
        readBefore(0) {}

  bool write(const Plan &plan, const ExtractOptions &options,
             std::vector<std::string> &created, std::string &error) override {
    ExtractOptions extractOptions = options;
    extractOptions.mapper = &mapper;
    began = std::chrono::steady_clock::now();
    readBefore = file.getBytesRead();
    return extractSdks(pkg, index, plan, extractOptions, stats, created,
                       error);
  }

  void report(Reporter &reporter) override {
    reporter.line(VERBOSE,
                  "  Extract pass: " + std::to_string(stats.chunks) + " of " +
                      plural(index.chunks.size(), "chunk", "chunks") +
                      " decoded, " +
                      formatBytes(file.getBytesRead() - readBefore) +
                      " read from the image, " +
                      formatSeconds(secondsSince(began)));
  }

private:
  const FileSource &file;
  const archive::Source &pkg;
  const Index &index;
  const EntryMapper &mapper;
  ChunkStats stats;
  std::chrono::steady_clock::time_point began;
  uint64_t readBefore;
};

} // unnamed namespace

bool isCommandLineToolsImage(const archive::Source &file) {
  Disk disk(1u << 20);
  std::string error;

  if (!disk.open(file, error))
    return false;

  FindPackages find;

  if (!disk.volume.walk(find, error))
    return false;

  return !find.hasXcode && !find.packages.empty();
}

bool processCommandLineTools(const FileSource &file, const std::string &path,
                             const std::string &fileName,
                             const RunOptions &options, std::ostream &out,
                             Reporter &report,
                             std::chrono::steady_clock::time_point started,
                             std::string &error) {
  report.line(NORMAL, "Reading " + fileName + " (" +
                          formatBytes(file.size()) + ")");
  Disk disk(static_cast<uint64_t>(std::max(1u, options.extract.jobs) + 4) *
            (4u << 20));

  if (!disk.open(file, error)) {
    error = path + ": " + error;
    return false;
  }

  FindPackages find;

  if (!disk.volume.walk(find, error)) {
    error = path + ": " + error;
    return false;
  }

  // The flat package (Xcode 6.3.1 and later) holds the packages as directories
  // of its table; the older images have a .mpkg without payloads.
  const image::HfsEntry *flat = nullptr;

  for (const image::HfsEntry &package : find.packages) {
    if (endsWith(package.path, ".pkg") && !flat)
      flat = &package;
  }

  if (flat == nullptr) {
    error = path + ": " + NoSdkText;
    return false;
  }

  HfsFileSource pkg(disk.volume, *flat);
  archive::XarReader xar;

  if (!xar.open(pkg, error)) {
    error = path + ": " + flat->path + ": " + error;
    return false;
  }

  std::vector<Payload> payloads;

  for (const archive::XarFile &member : xar.files()) {
    if (!member.hasData || !endsWith(member.path, "/Payload") ||
        member.encoding != archive::XarFile::STORED)
      continue;

    Payload payload;
    payload.package = member.path.substr(0, member.path.size() - 8);

    if (!xar.dataRange(member, payload.offset, payload.length, error)) {
      error = path + ": " + error;
      return false;
    }

    if (member.archivedChecksumStyle == "sha1")
      payload.checksum = member.archivedChecksum;

    probePayload(pkg, payload);
    payloads.push_back(payload);
  }

  report.line(VERBOSE, "  " + flat->path + ": " +
                           plural(payloads.size(), "payload", "payloads"));

  Payload *executables = nullptr;
  size_t sdkPayloads = 0;
  bool unsupported = false;

  for (Payload &payload : payloads) {
    report.line(DEBUG, "    " + payload.package + ": " +
                           (payload.kind == PAYLOAD_SDK
                                ? "SDKs"
                                : payload.kind == PAYLOAD_EXECUTABLES
                                      ? "executables"
                                      : "not needed") +
                           ", " + formatBytes(payload.length));

    if (payload.kind == PAYLOAD_SDK) {
      sdkPayloads++;
      unsupported = unsupported || payload.format != FORMAT_PBZX;
    } else if (payload.kind == PAYLOAD_EXECUTABLES &&
               payload.package.find("Executables") != std::string::npos &&
               payload.format == FORMAT_PBZX && executables == nullptr) {
      executables = &payload;
    }
  }

  if (sdkPayloads == 0) {
    error = path + ": " + NoSdkText;
    return false;
  }

  if (unsupported) {
    error = path + ": an SDK package of this image is not in the pbzx format";
    return false;
  }

  // "all" means the platforms that the input has; only a platform that is
  // named is an error here.
  std::vector<std::string> everything;
  std::string unknown;
  sdk::platformDirectories({"all"}, everything, unknown);

  if (!options.list && options.platforms != everything) {
    for (const std::string &platform : options.platforms) {
      if (platform != "MacOSX") {
        error = path + ": the Command Line Tools have only the SDK of macOS";
        return false;
      }
    }
  }

  // The chunks of the payloads that are read, one stream each.
  Index index;
  index.label = "the Command Line Tools image";
  std::vector<ChunkRun> sdkRuns;
  ChunkRun executablesRun(0, 0);
  bool haveExecutables = false;

  for (int pass = 0; pass < 2; pass++) {
    for (Payload &payload : payloads) {
      const bool wanted = pass == 0 ? payload.kind == PAYLOAD_SDK
                                    : &payload == executables;

      if (!wanted)
        continue;

      archive::SliceSource slice(pkg, payload.offset, payload.length);
      std::vector<archive::PbzxChunk> chunks;

      if (!archive::listPbzxChunks(slice, chunks, error)) {
        error = path + ": " + payload.package + ": " + error;
        return false;
      }

      payload.first = index.chunks.size();
      uint64_t start = 0;

      if (!index.chunks.empty())
        start = index.chunks.back().start + index.chunks.back().size;

      index.streams.push_back(index.chunks.size());

      for (archive::PbzxChunk chunk : chunks) {
        chunk.offset += payload.offset;
        chunk.start += start;
        index.chunks.push_back(chunk);
      }

      payload.last = index.chunks.size() - 1;

      if (pass == 0)
        sdkRuns.push_back(ChunkRun(payload.first, payload.last));
      else {
        executablesRun = ChunkRun(payload.first, payload.last);
        haveExecutables = true;
      }
    }
  }

  index.firstHeader.assign(index.chunks.size(), NoHeader);
  index.masks.assign(index.chunks.size(), 0);

  if (options.verify) {
    for (const Payload &payload : payloads) {
      if (payload.kind == PAYLOAD_SDK && !checkChecksum(pkg, payload, error)) {
        error = path + ": " + error;
        return false;
      }
    }
  }

  CltMapper mapper;
  IndexBuilder builder(index, error);
  std::unique_ptr<EntryReader> reader =
      makeCpioEntryReader(builder.handler(), &mapper);
  ChunkStats stats;
  const auto begin = std::chrono::steady_clock::now();
  const uint64_t readBefore = file.getBytesRead();
  const unsigned threads = std::max(1u, options.extract.jobs);
  std::string reason;
  {
    StreamConsumer consumer(*reader, builder, index.chunks, sdkRuns);

    if (!decodeChunks(pkg, index.chunks, sdkRuns, threads, consumer, stats,
                      reason)) {
      error = path + ": " + (builder.hasFailed() ? error : reason);
      return false;
    }
  }

  // The libc++ headers of the tools go into an SDK that has none of its own.
  bool needLibcxx = false;

  for (const SdkDirectory &directory : index.directories)
    needLibcxx = needLibcxx || !directory.hasLibcxxVersion;

  if (needLibcxx && haveExecutables) {
    if (options.verify && !checkChecksum(pkg, *executables, error)) {
      error = path + ": " + error;
      return false;
    }

    std::vector<ChunkRun> runs(1, executablesRun);
    StreamConsumer consumer(*reader, builder, index.chunks, runs);

    if (!decodeChunks(pkg, index.chunks, runs, threads, consumer, stats,
                      reason)) {
      error = path + ": " + (builder.hasFailed() ? error : reason);
      return false;
    }
  }

  index.apps.push_back("Xcode.app");
  report.line(VERBOSE,
              "  Index pass: " + plural(stats.chunks, "chunk", "chunks") +
                  " decoded of " +
                  plural(index.chunks.size(), "chunk", "chunks") + ", " +
                  formatBytes(file.getBytesRead() - readBefore) +
                  " read from the image, " +
                  formatSeconds(secondsSince(begin)) +
                  (needLibcxx ? (haveExecutables
                                     ? ", libc++ headers from " +
                                           executables->package
                                     : ", an SDK has no libc++ headers")
                              : ""));

  if (options.verify)
    report.line(NORMAL, "Checksums of the packages (SHA-1): ok");

  CltWriter writer(file, pkg, index, mapper);
  return runPlan(path, index, options, out, report, started, writer, error);
}

} // namespace extract
