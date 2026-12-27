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

#include "common/base/util/bytes.h"
#include "common/base/util/format.h"
#include "common/base/util/text.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/cpio.h"
#include "common/formats/archive/pbzx.h"
#include "common/formats/archive/xar-signature.h"
#include "common/formats/archive/xar.h"
#include "common/formats/image/hfs-disk.h"
#include "common/formats/image/hfsplus.h"
#include "common/formats/image/udif.h"
#include "extract/entry-reader.h"
#include "extract/plan-run.h"
#include "extract/signature.h"
#include "sdk/path.h"
#include "sdk/platforms.h"

namespace extract {

namespace {

const char *const NoSdkText =
    "this Command Line Tools image has no SDK: it installs its headers into "
    "/usr and /System/Library/Frameworks. Use the Command Line Tools of Xcode "
    "8.2 or later, or a full Xcode";

// What the payload of a package holds, by the first entries of its cpio
// archive (which start with the directory chain of its content).
enum PayloadKind {
  PAYLOAD_OTHER,
  PAYLOAD_SDK,       // Library/Developer/CommandLineTools/SDKs
  PAYLOAD_EXECUTABLES // Library/Developer/CommandLineTools/ without SDKs
};

enum PayloadFormat { FORMAT_OTHER, FORMAT_PBZX };

const std::string Root = "Library/Developer/CommandLineTools/";

// The disk image and the volume in it (as in dmg.cpp).
struct Disk {
  explicit Disk(uint64_t cacheBytes) : udif(cacheBytes) {}

  bool open(const archive::Source &file, std::string &error) {
    if (!udif.open(file, error))
      return false;

    switch (hfs.open(udif, error)) {
    case image::HfsDisk::OPENED:
      return true;
    case image::HfsDisk::NO_VOLUME:
      error = "no HFS+ volume in the disk image (" + error + ")";
      return false;
    default:
      return false;
    }
  }

  image::UdifImage udif;
  image::HfsDisk hfs;
};

// The installer packages in the root of the volume and the directories in it:
// "Command Line Tools*.pkg" (a flat package of packages), and in the root
// the packages "CLTools_*.pkg" of the tools for macOS 10.13, each a flat
// package of its own.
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

    if (util::startsWith(name, "Command Line Tools") && depth <= 2 &&
        (util::endsWith(name, ".pkg") || util::endsWith(name, ".mpkg")))
      packages.push_back(e);

    if (depth == 1 && util::startsWith(name, "CLTools_") &&
        util::endsWith(name, ".pkg"))
      loose.push_back(e);

    return CONTINUE;
  }

  bool hasXcode;
  std::vector<image::HfsEntry> packages;
  std::vector<image::HfsEntry> loose;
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

    if (!util::startsWith(path, Root))
      return false;

    const std::string rest = path.substr(Root.size());
    static const std::string Dev = "Xcode.app/Contents/Developer/";

    if (util::startsWith(rest, "SDKs/")) {
      e.name = Dev + "Platforms/MacOSX.platform/Developer/" + rest;
    } else if (rest == "usr/include/c++/v1" ||
               util::startsWith(rest, "usr/include/c++/v1/")) {
      e.name = Dev + "Toolchains/XcodeDefault.xctoolchain/" + rest;
    } else {
      return false;
    }

    e.nlink = 1;
    return true;
  }
};

// The files of the packages one after the other as one source, so that the
// payloads of several packages are ranges of one source, as the chunks of
// the index need. A range may not cross two files.
class PackageFiles : public archive::Source {
public:
  PackageFiles() : total(0) {}

  // Returns the offset of the file in this source.
  uint64_t add(const archive::Source &file) {
    const uint64_t start = total;
    files.push_back(&file);
    starts.push_back(start);
    total += file.size();
    return start;
  }

  uint64_t size() const override { return total; }

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override {
    if (offset > total || size > total - offset) {
      error = "read beyond the end of the packages";
      return false;
    }

    for (size_t i = 0; size != 0; i++) {
      const uint64_t end = starts[i] + files[i]->size();

      if (offset >= end)
        continue;

      const size_t part = static_cast<size_t>(
          std::min<uint64_t>(size, end - offset));

      if (!files[i]->read(offset - starts[i], buffer, part, error))
        return false;

      buffer += part;
      offset += part;
      size -= part;
    }

    return true;
  }

private:
  std::vector<const archive::Source *> files;
  std::vector<uint64_t> starts;
  uint64_t total;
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
    if (util::startsWith(name, Root + "SDKs"))
      return PAYLOAD_SDK;
  }

  // The chain of directories ends with a few entries of the tools themselves.
  for (const std::string &name : names) {
    if (util::startsWith(name, Root))
      return PAYLOAD_EXECUTABLES;
  }

  return PAYLOAD_OTHER;
}

// Reads the start of a payload and says what it is. False if it is damaged:
// it could be the payload of an SDK, which must not be left out.
bool probePayload(const archive::Source &pkg, Payload &payload,
                  std::string &error) {
  std::vector<uint8_t> head(
      static_cast<size_t>(std::min<uint64_t>(payload.length, 16)));

  if (head.size() < 4)
    return true;

  if (!pkg.read(payload.offset, head.data(), head.size(), error))
    return false;

  std::vector<uint8_t> data;

  if (memcmp(head.data(), "pbzx", 4) == 0 && head.size() >= 16) {
    payload.format = FORMAT_PBZX;
    uint8_t header[16];

    if (payload.length < 28) {
      error = "a pbzx chunk header is cut off";
      return false;
    }

    if (!pkg.read(payload.offset + 12, header, 16, error))
      return false;

    const uint64_t size = util::readBE64(header);
    const uint64_t stored = util::readBE64(header + 8);

    if (size == 0 || size > (64u << 20) || stored == 0 ||
        stored > archive::pbzxMaxStoredSize(size) ||
        stored > payload.length - 28) {
      error = "invalid size of a pbzx chunk";
      return false;
    }

    archive::PbzxChunk chunk;
    chunk.offset = payload.offset + 28;
    chunk.storedSize = stored;
    chunk.size = size;
    chunk.raw = size == stored;
    std::vector<uint8_t> in(static_cast<size_t>(stored));
    data.resize(static_cast<size_t>(size));

    if (!pkg.read(chunk.offset, in.data(), in.size(), error) ||
        !archive::decodePbzxChunk(chunk, in.data(), data.data(), error))
      return false;
  } else {
    // Only pbzx payloads hold an SDK. The gzip and bzip2 payloads of the
    // oldest images are not decoded.
    return true;
  }

  FirstNames names;
  archive::CpioReader reader(names);
  reader.start(0);
  // An error in a cut-off entry does not matter: the names so far do.
  reader.feed(data.data(), data.size(), error);
  payload.kind = kindOf(names.names);
  error.clear();
  return true;
}

// The SHA-1 of the stored payload against the table of the package. A
// payload without a SHA-1 there passes; see the report of the checksums.
bool checkChecksum(const archive::Source &pkg, const Payload &payload,
                   std::string &error) {
  if (payload.checksum.empty())
    return true;

  std::unique_ptr<crypto::Hasher> sha =
      crypto::getBackend().createHasher(crypto::SHA1);
  std::vector<uint8_t> buffer(4u << 20);

  for (uint64_t done = 0; done < payload.length;) {
    const size_t size = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), payload.length - done));

    if (!pkg.read(payload.offset + done, buffer.data(), size, error))
      return false;

    sha->update(buffer.data(), size);
    done += size;
  }

  uint8_t digest[20];
  sha->finish(digest);
  static const char Digits[] = "0123456789abcdef";
  std::string hex;

  for (uint8_t b : digest) {
    hex += Digits[b >> 4];
    hex += Digits[b & 15];
  }

  if (hex != util::asciiLower(payload.checksum)) {
    error = "the checksum of " + payload.package + " is wrong";
    return false;
  }

  return true;
}

// Feeds the chunks of the runs to a reader, each run from the start of its
// first chunk (a payload begins with a cpio header).
class StreamConsumer : public archive::ChunkConsumer {
public:
  StreamConsumer(EntryReader &reader, IndexBuilder &builder,
                 const std::vector<archive::PbzxChunk> &chunks,
                 const std::vector<archive::ChunkRun> &runs)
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
  const std::vector<archive::ChunkRun> &runs;
};

class CltWriter : public SdkWriter {
public:
  CltWriter(const archive::FileSource &file, const archive::Source &pkg,
            const Index &index, const EntryMapper &mapper)
      : file(file), pkg(pkg), index(index), mapper(mapper), stats(),
        readBefore(0) {}

  bool write(const Plan &plan, const ExtractOptions &options,
             PendingFiles &outputs, std::string &error) override {
    ExtractOptions extractOptions = options;
    extractOptions.mapper = &mapper;
    began = std::chrono::steady_clock::now();
    readBefore = file.getBytesRead();
    return extractSdks(pkg, index, plan, extractOptions, stats, outputs,
                       error);
  }

  void report(Reporter &reporter) override {
    reporter.line(VERBOSE,
                  "  Extract pass: " + std::to_string(stats.chunks) + " of " +
                      util::plural(index.chunks.size(), "chunk", "chunks") +
                      " decoded, " +
                      util::formatBytes(file.getBytesRead() - readBefore) +
                      " read from the image, " +
                      util::formatSeconds(secondsSince(began)));
  }

private:
  const archive::FileSource &file;
  const archive::Source &pkg;
  const Index &index;
  const EntryMapper &mapper;
  archive::ChunkStats stats;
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

  if (!disk.hfs.volume().walk(find, error))
    return false;

  return !find.hasXcode && (!find.packages.empty() || !find.loose.empty());
}

bool checkToolsPlatforms(const RunOptions &options, const std::string &path,
                         std::string &error) {
  // "all" means the platforms that the input has; only a platform that is
  // named is an error here.
  std::string missing;

  for (const std::string &platform : options.namedPlatforms) {
    if (platform != "MacOSX") {
      missing += missing.empty() ? "" : ", ";
      missing += sdk::optionOf(platform);
    }
  }

  if (options.list || missing.empty())
    return true;

  error = path + ": no SDK of " + missing +
          " found: the Command Line Tools have only the SDK of macOS";
  return false;
}

bool processCommandLineTools(const archive::FileSource &file,
                             const std::string &path,
                             const std::string &fileName,
                             const RunOptions &options, std::ostream &out,
                             Reporter &report,
                             std::chrono::steady_clock::time_point started,
                             std::string &error) {
  report.line(NORMAL, "Reading " + fileName + " (" +
                          util::formatBytes(file.size()) + ")");
  Disk disk(static_cast<uint64_t>(std::max(1u, options.extract.jobs) + 4) *
            (4u << 20));
  std::unique_ptr<PhaseNotice> notice(
      new PhaseNotice(report, "Reading the disk image",
                      archive::bytesReadFromNow(file), file.size()));

  if (!disk.open(file, error)) {
    error = path + ": " + error;
    return false;
  }

  FindPackages find;

  if (!disk.hfs.volume().walk(find, error)) {
    error = path + ": " + error;
    return false;
  }

  // The flat package (Xcode 6.3.1 and later) holds the packages as directories
  // of its table; the older images have a .mpkg without payloads. The tools
  // for macOS 10.13 have no such package but a flat package for each part.
  std::vector<const image::HfsEntry *> packageFiles;
  bool loose = false;

  for (const image::HfsEntry &package : find.packages) {
    if (util::endsWith(package.path, ".pkg") && packageFiles.empty())
      packageFiles.push_back(&package);
  }

  if (packageFiles.empty()) {
    loose = !find.loose.empty();

    for (const image::HfsEntry &package : find.loose)
      packageFiles.push_back(&package);
  }

  if (packageFiles.empty()) {
    error = path + ": " + NoSdkText;
    return false;
  }

  std::vector<std::unique_ptr<image::HfsFileSource> > sources;
  std::vector<std::string> signatures;
  PackageFiles pkg;
  std::vector<Payload> payloads;
  std::string damagedTools; // the message for a damaged package of them

  for (const image::HfsEntry *package : packageFiles) {
    sources.emplace_back(
        new image::HfsFileSource(disk.hfs.volume(), *package));
    const uint64_t base = pkg.add(*sources.back());
    archive::XarReader xar;

    if (!xar.open(*sources.back(), error)) {
      error = path + ": " + package->path + ": " + error;
      return false;
    }

    // Before anything is read from the package, let alone written.
    if (options.verifySignature) {
      std::string text;
      const std::string label = path + ": " + package->path;

      if (!checkAppleSignature(xar, label, text, error))
        return false;

      if (!archive::verifyXarMembers(xar, error)) {
        error = label + ": damaged: " + error;
        return false;
      }

      if (std::find(signatures.begin(), signatures.end(), text) ==
          signatures.end())
        signatures.push_back(text);
    }

    for (const archive::XarFile &member : xar.files()) {
      const bool isPayload =
          loose ? member.path == "Payload"
                : util::endsWith(member.path, "/Payload");

      if (!member.hasData || !isPayload ||
          member.encoding != archive::XarFile::STORED)
        continue;

      Payload payload;
      payload.package =
          loose ? package->path
                : member.path.substr(0, member.path.size() - 8);

      if (!xar.dataRange(member, payload.offset, payload.length, error)) {
        error = path + ": " + error;
        return false;
      }

      payload.offset += base;

      if (member.archivedChecksumStyle == "sha1")
        payload.checksum = member.archivedChecksum;

      if (!probePayload(pkg, payload, error)) {
        error = path + ": " + payload.package + ": damaged: " + error;

        // The package of the tools is only needed for an SDK without libc++
        // headers, which is known after the SDKs were read.
        if (payload.package.find("Executables") == std::string::npos)
          return false;

        damagedTools = error;
      }

      payloads.push_back(payload);
    }
  }

  notice->end();

  // One line for the packages that have the same certificates.
  for (const std::string &text : signatures)
    report.line(NORMAL, text);

  report.line(VERBOSE,
              "  " +
                  (loose ? util::plural(packageFiles.size(), "package",
                                        "packages")
                         : packageFiles[0]->path) +
                  ": " + util::plural(payloads.size(), "payload", "payloads"));

  Payload *executables = nullptr;
  size_t sdkPayloads = 0;

  for (Payload &payload : payloads) {
    report.line(DEBUG,
                "    " + payload.package + ": " +
                    (payload.kind == PAYLOAD_SDK           ? "SDKs"
                     : payload.kind == PAYLOAD_EXECUTABLES ? "executables"
                                                           : "not needed") +
                    ", " + util::formatBytes(payload.length));

    if (payload.kind == PAYLOAD_SDK) {
      sdkPayloads++;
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

  if (!checkToolsPlatforms(options, path, error))
    return false;

  // The chunks of the payloads that are read, one stream each.
  Index index;
  index.label = "the Command Line Tools image";
  std::vector<archive::ChunkRun> sdkRuns;
  archive::ChunkRun executablesRun(0, 0);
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
        sdkRuns.push_back(archive::ChunkRun(payload.first, payload.last));
      else {
        executablesRun = archive::ChunkRun(payload.first, payload.last);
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

  notice.reset(new PhaseNotice(report, "Reading the index",
                               archive::bytesReadFromNow(file), file.size()));
  CltMapper mapper;
  IndexBuilder builder(index, error);
  std::unique_ptr<EntryReader> reader =
      makeCpioEntryReader(builder.handler(), &mapper);
  archive::ChunkStats stats;
  const auto begin = std::chrono::steady_clock::now();
  const uint64_t readBefore = file.getBytesRead();
  const unsigned threads = std::max(1u, options.extract.jobs);
  std::string reason;
  {
    StreamConsumer consumer(*reader, builder, index.chunks, sdkRuns);

    if (!archive::decodeChunks(pkg, index.chunks, sdkRuns, threads, consumer,
                               stats, reason)) {
      error = path + ": " + (builder.hasFailed() ? error : reason);
      return false;
    }
  }

  // The libc++ headers of the tools go into an SDK that has none of its own.
  bool needLibcxx = false;

  for (const SdkDirectory &directory : index.directories)
    needLibcxx = needLibcxx || !directory.hasLibcxxVersion;

  if (needLibcxx && !haveExecutables && !damagedTools.empty()) {
    error = damagedTools;
    return false;
  }

  if (needLibcxx && haveExecutables) {
    if (options.verify && !checkChecksum(pkg, *executables, error)) {
      error = path + ": " + error;
      return false;
    }

    std::vector<archive::ChunkRun> runs(1, executablesRun);
    StreamConsumer consumer(*reader, builder, index.chunks, runs);

    if (!archive::decodeChunks(pkg, index.chunks, runs, threads, consumer,
                               stats, reason)) {
      error = path + ": " + (builder.hasFailed() ? error : reason);
      return false;
    }
  }

  index.apps.push_back("Xcode.app");
  notice->end();

  // The payloads that were read, and those of them with a checksum.
  size_t readPayloads = 0, checkedPayloads = 0;

  for (const Payload &payload : payloads) {
    if (payload.kind == PAYLOAD_SDK ||
        (needLibcxx && haveExecutables && &payload == executables)) {
      readPayloads++;
      checkedPayloads += !payload.checksum.empty();
    }
  }
  report.line(
      VERBOSE,
      "  Index pass: " + util::plural(stats.chunks, "chunk", "chunks") +
          " decoded of " +
          util::plural(index.chunks.size(), "chunk", "chunks") + ", " +
          util::formatBytes(file.getBytesRead() - readBefore) +
          " read from the image, " + util::formatSeconds(secondsSince(begin)) +
          (needLibcxx ? (haveExecutables
                             ? ", libc++ headers from " + executables->package
                             : ", an SDK has no libc++ headers")
                      : ""));

  if (options.verify) {
    std::string result = "ok";

    if (checkedPayloads == 0)
      result = "the packages have none";
    else if (checkedPayloads < readPayloads)
      result = "ok for " + std::to_string(checkedPayloads) + " of " +
               std::to_string(readPayloads) + " packages, the others have none";

    report.line(NORMAL, "Checksums of the packages (SHA-1): " + result);
  }

  CltWriter writer(file, pkg, index, mapper);
  return runPlan(path, index, options, out, report, started, writer, error);
}

} // namespace extract
