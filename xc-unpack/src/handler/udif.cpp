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

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <map>
#include <vector>

#include "common/base/util/text.h"
#include "common/base/platform/platform.h"
#include "common/base/udif/trailer.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/range.h"
#include "common/formats/compress/lzfse.h"
#include "common/formats/image/hfs-disk.h"
#include "common/formats/image/hfsplus.h"
#include "common/formats/image/partitions.h"
#include "common/formats/image/udif.h"
#include "handler/extract-session.h"
#include "handler/handler.h"
#include "handler/stream.h"
#include "listing/listing.h"

namespace handler {

namespace {

const char *blockTypeName(uint32_t type) {
  switch (type) {
  case image::UDIF_ZERO:
    return "zero";
  case image::UDIF_RAW:
    return "raw";
  case image::UDIF_IGNORE:
    return "ignore";
  case image::UDIF_ADC:
    return "adc";
  case image::UDIF_ZLIB:
    return "zlib";
  case image::UDIF_BZIP2:
    return "bzip2";
  case image::UDIF_LZFSE:
    return "lzfse";
  case image::UDIF_LZMA:
    return "lzma";
  default:
    return "other";
  }
}

unsigned long long big(uint64_t value) {
  return static_cast<unsigned long long>(value);
}

// "ls": the entries of the HFS+ volume, in the columns that the scripts of
// xc-sdk-gen parse (tests/scripts/compare-hfs.py).
class Lister : public image::HfsVisitor {
public:
  Lister(Context &context, const image::HfsVolume &volume)
      : context(context), volume(volume), failed(false), writeFailed(false) {}

  Action entry(const image::HfsEntry &e) override {
    static const char *const Types[] = {"file", "dir", "symlink", "other"};
    static const char *const Storage[] = {"plain", "decmpfs-attr",
                                          "decmpfs-rsrc", "unsupported"};
    std::string extra;
    std::string error;

    if (e.type == image::HfsEntry::SYMLINK) {
      if (!volume.readLink(e, extra, error)) {
        extra = "ERROR " + error;
        failed = true;
      }
    } else if (context.request.hash && e.type == image::HfsEntry::FILE) {
      std::unique_ptr<crypto::Hasher> sha =
          crypto::getBackend().createHasher(crypto::SHA1);
      std::vector<uint8_t> buffer(PieceSize);

      for (uint64_t pos = 0; pos < e.size;) {
        const size_t part = static_cast<size_t>(
            std::min<uint64_t>(buffer.size(), e.size - pos));

        if (!volume.readFile(e, pos, buffer.data(), part, error)) {
          extra = "ERROR " + error;
          failed = true;
          break;
        }

        sha->update(buffer.data(), part);
        pos += part;
      }

      if (extra.empty()) {
        uint8_t digest[20];
        sha->finish(digest);
        static const char Digits[] = "0123456789abcdef";

        for (size_t i = 0; i < sizeof(digest); i++) {
          extra += Digits[digest[i] >> 4];
          extra += Digits[digest[i] & 15];
        }
      }
    }

    const bool raw = context.request.raw;
    const bool ok = context.output.print(
        "%s\t%s\t%o\t%u\t%u\t%lld\t%llu\t%llu\t%s\t%s\n",
        (raw ? e.path : util::escape(e.path)).c_str(), Types[e.type],
        e.mode, e.uid, e.gid, static_cast<long long>(e.mtime), big(e.size),
        big(e.linkInode), Storage[e.storage],
        (raw || extra.compare(0, 5, "ERROR") == 0 ? extra
                                                  : util::escape(extra))
            .c_str());

    if (!ok) {
      writeFailed = true;
      return STOP;
    }

    return CONTINUE;
  }

  Context &context;
  const image::HfsVolume &volume;
  bool failed;
  bool writeFailed;
};

bool needsLzfse(const image::HfsEntry &entry) {
  return (entry.compression == 11 || entry.compression == 12) &&
         !compress::lzfseAvailable();
}

// "cat <path>".
class Catter : public image::HfsVisitor {
public:
  Catter(Context &context, const image::HfsVolume &volume)
      : context(context), volume(volume), wanted(normalizePath(
                                              context.request.path)),
        found(false), failed(false) {}

  Action entry(const image::HfsEntry &e) override {
    if (normalizePath(e.path) != wanted)
      return CONTINUE;

    found = true;

    if (e.type == image::HfsEntry::DIRECTORY) {
      context.error = "'" + e.path + "' is a directory";
      failed = true;
    } else if (e.type == image::HfsEntry::SYMLINK) {
      std::string target;

      if (!volume.readLink(e, target, context.error)) {
        context.unsupportedCompression = needsLzfse(e);
        failed = true;
      } else {
        target += "\n";

        if (!context.output.write(
                reinterpret_cast<const uint8_t *>(target.data()),
                target.size())) {
          context.error = "cannot write the output";
          failed = true;
        }
      }
    } else if (e.type == image::HfsEntry::OTHER) {
      context.error = "'" + e.path + "' is not a regular file";
      failed = true;
    } else {
      std::vector<uint8_t> buffer(PieceSize);

      for (uint64_t pos = 0; pos < e.size;) {
        const size_t part = static_cast<size_t>(
            std::min<uint64_t>(buffer.size(), e.size - pos));

        if (!volume.readFile(e, pos, buffer.data(), part, context.error)) {
          context.unsupportedCompression = needsLzfse(e);
          failed = true;
          break;
        }

        if (!context.output.write(buffer.data(), part)) {
          context.error = "cannot write the output";
          failed = true;
          break;
        }

        pos += part;
      }
    }

    return STOP;
  }

  Context &context;
  const image::HfsVolume &volume;
  std::string wanted;
  bool found;
  bool failed;
};

// "x": writes the entries. A hard link is a copy: every entry has the data.
class Extracter : public image::HfsVisitor {
public:
  Extracter(const image::HfsVolume &volume, unpack::Extractor &extractor)
      : volume(volume), extractor(extractor), failed(false),
        unsupported(false) {}

  Action entry(const image::HfsEntry &e) override {
    unpack::Entry x;
    x.path = e.path;
    x.hasMode = x.hasMtime = true;
    x.mode = e.mode & 07777;
    x.mtime = e.mtime;

    switch (e.type) {
    case image::HfsEntry::DIRECTORY:
      x.type = unpack::Entry::DIRECTORY;
      break;
    case image::HfsEntry::SYMLINK:
      x.type = unpack::Entry::SYMLINK;
      break;
    case image::HfsEntry::FILE:
      x.type = unpack::Entry::FILE;
      x.size = e.size;
      break;
    default:
      x.type = unpack::Entry::OTHER;
      x.kind = "a special file";
      break;
    }

    bool selected = false;

    if (!extractor.scan(x, selected, error))
      return stop();

    if (!selected)
      return CONTINUE;

    if (x.type == unpack::Entry::DIRECTORY) {
      if (!extractor.makeDirectory(x, error))
        return stop();
    } else if (x.type == unpack::Entry::SYMLINK) {
      if (!volume.readLink(e, x.link, error)) {
        unsupported = needsLzfse(e);
        return stop();
      }

      if (!extractor.makeSymlink(x, error))
        return stop();
    } else if (!writeFile(e, x)) {
      return stop();
    }

    return CONTINUE;
  }

  const image::HfsVolume &volume;
  unpack::Extractor &extractor;
  bool failed;
  bool unsupported;
  std::string error;

private:
  Action stop() {
    failed = true;
    return STOP;
  }

  bool writeFile(const image::HfsEntry &e, const unpack::Entry &x) {
    if (!extractor.beginFile(x, true, std::vector<unpack::Entry>(), error))
      return false;

    std::vector<uint8_t> buffer(PieceSize);

    for (uint64_t pos = 0; pos < e.size;) {
      const size_t part = static_cast<size_t>(
          std::min<uint64_t>(buffer.size(), e.size - pos));
      std::string reason;

      if (!volume.readFile(e, pos, buffer.data(), part, reason)) {
        unsupported = needsLzfse(e);
        error = "cannot read '" + util::escape(e.path) + "': " + reason;
        return false;
      }

      if (!extractor.write(buffer.data(), part, error))
        return false;

      pos += part;
    }

    return extractor.endFile(error);
  }
};

// "rsrc": the raw resource fork of the file.
class Finder : public image::HfsVisitor {
public:
  Finder(Context &context, const archive::Source &volume, uint32_t blockSize)
      : context(context), wanted(normalizePath(context.request.path)),
        volume(volume), blockSize(blockSize), found(false), failed(false) {}

  Action entry(const image::HfsEntry &e) override {
    if (normalizePath(e.path) != wanted)
      return CONTINUE;

    found = true;
    uint64_t left = e.rsrcSize;

    for (const image::HfsExtent &extent : e.rsrcExtents) {
      const uint64_t size = std::min<uint64_t>(
          left, static_cast<uint64_t>(extent.count) * blockSize);

      if (!archive::copyRange(
              volume, static_cast<uint64_t>(extent.start) * blockSize, size,
              context.output.out, context.error)) {
        failed = true;
        break;
      }

      left -= size;
    }

    return STOP;
  }

  Context &context;
  std::string wanted;
  const archive::Source &volume;
  uint32_t blockSize;
  bool found;
  bool failed;
};

// An APFS container starts with its superblock, which has the magic number
// "NXSB" after the 32 bytes of the object header. There is no reader for
// APFS; this is only for the messages.
bool holdsApfs(const archive::Source &disk, const image::Partition &p) {
  uint8_t magic[4];
  std::string error;

  return p.size >= 36 &&
         disk.read(p.offset + 32, magic, sizeof(magic), error) &&
         memcmp(magic, "NXSB", sizeof(magic)) == 0;
}

class UdifHandler : public Handler {
public:
  detect::Format format() const override { return detect::UDIF; }

  Status info(Context &context) override;
  Status list(Context &context) override;
  Status cat(Context &context) override;
  Status extract(Context &context) override;
  Status dump(Context &context) override;
  Status bench(Context &context) override;
  Status rsrc(Context &context) override;

private:
  static bool openVolume(Context &context, image::UdifImage &udif,
                         image::HfsDisk &disk, Status &status);
};

bool UdifHandler::openVolume(Context &context, image::UdifImage &udif,
                             image::HfsDisk &disk, Status &status) {
  if (!udif.open(*context.source, context.error,
                 &context.unsupportedCompression)) {
    status = FAILED;
    return false;
  }

  switch (disk.open(udif, context.error)) {
  case image::HfsDisk::OPENED:
    return true;
  case image::HfsDisk::NO_VOLUME: {
    std::vector<image::Partition> partitions;
    std::string error;
    context.error = "no HFS+ volume";
    status = UNSUPPORTED;

    if (image::readPartitions(udif, partitions, error)) {
      for (const image::Partition &p : partitions) {
        if (holdsApfs(udif, p))
          context.error = "the image holds an APFS volume; APFS is not "
                          "supported";
      }
    }

    return false;
  }
  default:
    status = FAILED;
    return false;
  }
}

Status UdifHandler::info(Context &context) {
  image::UdifImage udif;

  if (!udif.open(*context.source, context.error,
                 &context.unsupportedCompression))
    return FAILED;

  uint8_t trailer[udif::TrailerSize];

  if (!context.source->read(context.source->size() - udif::TrailerSize,
                            trailer, sizeof(trailer), context.error))
    return FAILED;

  io::Output &out = context.output;
  out.print("format: UDIF disk image\n");
  out.print("trailer: version %u, data fork %llu bytes at %llu, property "
            "list %llu bytes at %llu\n",
            udif::getVersion(trailer), big(udif::getDataForkLength(trailer)),
            big(udif::getDataForkOffset(trailer)),
            big(udif::getXmlLength(trailer)), big(udif::getXmlOffset(trailer)));
  out.print("signature: %s\n", udif::getSignatureLength(trailer) != 0
                                   ? "present, not verified"
                                   : "none");
  std::map<std::string, size_t> kinds;

  for (const image::UdifBlock &block : udif.blocks())
    kinds[blockTypeName(block.type)]++;

  out.print("disk %llu bytes, %llu tables, %llu blocks:", big(udif.size()),
            big(udif.tables().size()), big(udif.blocks().size()));

  for (const std::pair<const std::string, size_t> &kind : kinds)
    out.print(" %s=%llu", kind.first.c_str(), big(kind.second));

  out.print("\n");
  std::vector<image::Partition> partitions;

  if (!image::readPartitions(udif, partitions, context.error))
    return FAILED;

  for (size_t i = 0; i < partitions.size(); i++) {
    const image::Partition &p = partitions[i];
    out.print("partition %llu: %s %s '%s' offset %llu size %llu\n", big(i),
              p.scheme.c_str(), p.type.c_str(), p.name.c_str(), big(p.offset),
              big(p.size));

    if (holdsApfs(udif, p))
      out.print("partition %llu: APFS, not supported\n", big(i));
  }

  out.checked("the block tables and the position of every block");
  out.notChecked("the CRC-32 of the data fork and of the blocks");
  out.notChecked("the signature");
  return OK;
}

Status UdifHandler::list(Context &context) {
  image::UdifImage udif;
  image::HfsDisk disk;
  Status status = OK;

  if (!openVolume(context, udif, disk, status))
    return status;

  const image::HfsVolume &volume = disk.volume();
  context.output.printError("volume '%s'%s, blocks of %u bytes\n",
                            volume.volumeName().c_str(),
                            volume.isCaseSensitive() ? " (HFSX)" : "",
                            volume.blockSize());
  Lister lister(context, volume);

  if (!disk.volume().walk(lister, context.error))
    return FAILED;

  if (lister.writeFailed) {
    context.error = "cannot write the output";
    return FAILED;
  }

  context.output.notChecked("the CRC-32 of the blocks");
  return lister.failed ? PARTIAL : OK;
}

Status UdifHandler::cat(Context &context) {
  if (!context.request.hasPath) {
    context.error = "disk images need a path (see 'ls'); 'dump' writes a "
                    "partition";
    return FAILED;
  }

  image::UdifImage udif;
  image::HfsDisk disk;
  Status status = OK;

  if (!openVolume(context, udif, disk, status))
    return status;

  Catter catter(context, disk.volume());

  if (!disk.volume().walk(catter, context.error))
    return FAILED;

  if (catter.failed)
    return FAILED;

  if (!catter.found) {
    context.error = "no such entry: " + context.request.path;
    return FAILED;
  }

  context.output.notChecked("the CRC-32 of the blocks");
  return OK;
}

Status UdifHandler::extract(Context &context) {
  image::UdifImage udif;
  image::HfsDisk disk;
  Status status = OK;

  if (!openVolume(context, udif, disk, status))
    return status;

  ExtractSession session(context);

  if (!session.open())
    return FAILED;

  Extracter extracter(disk.volume(), session.extractor());

  if (!disk.volume().walk(extracter, context.error) || extracter.failed) {
    context.unsupportedCompression = extracter.unsupported;

    if (extracter.failed)
      context.error = extracter.error;

    return FAILED;
  }

  context.output.notChecked("the CRC-32 of the blocks");
  return session.finish();
}

Status UdifHandler::dump(Context &context) {
  image::UdifImage udif;

  if (!udif.open(*context.source, context.error,
                 &context.unsupportedCompression))
    return FAILED;

  std::vector<image::Partition> partitions;

  if (!image::readPartitions(udif, partitions, context.error))
    return FAILED;

  if (context.request.partition >= partitions.size()) {
    context.error = "no such partition";
    return FAILED;
  }

  const image::Partition &p = partitions[context.request.partition];
  archive::SliceSource slice(udif, p.offset, p.size);
  return archive::copyRange(slice, 0, slice.size(), context.output.out,
                            context.error)
             ? OK
             : FAILED;
}

// The threads take the next piece of 4 MiB of the disk until it is read.
Status UdifHandler::bench(Context &context) {
  image::UdifImage udif;

  if (!udif.open(*context.source, context.error,
                 &context.unsupportedCompression))
    return FAILED;

  const unsigned threadCount = context.request.threads;
  const uint64_t piece = 4u << 20;
  std::atomic<uint64_t> next(0);
  std::atomic<int> failures(0);
  std::atomic<uint64_t> sum(0);
  std::vector<platform::Thread> threads(threadCount);
  const std::chrono::steady_clock::time_point begin =
      std::chrono::steady_clock::now();

  for (platform::Thread &thread : threads) {
    thread.start([&]() {
      std::vector<uint8_t> buffer(static_cast<size_t>(piece));
      std::string error;

      for (;;) {
        const uint64_t at = next.fetch_add(piece);

        if (at >= udif.size())
          return;

        const size_t size = static_cast<size_t>(
            std::min<uint64_t>(piece, udif.size() - at));

        if (!udif.read(at, buffer.data(), size, error)) {
          failures++;
          return;
        }

        uint64_t local = 0;

        for (size_t i = 0; i < size; i += 64)
          local += buffer[i];

        sum += local;
      }
    });
  }

  for (platform::Thread &thread : threads)
    thread.join();

  const double seconds = std::chrono::duration<double>(
      std::chrono::steady_clock::now() - begin).count();
  context.output.print(
      "%u threads: %.1f s, %.0f MB/s of disk (checksum %llu)%s\n",
      threadCount, seconds, udif.size() / 1e6 / seconds, big(sum.load()),
      failures ? ", READ ERRORS" : "");

  if (failures) {
    context.error = "cannot read the disk";
    return FAILED;
  }

  return OK;
}

Status UdifHandler::rsrc(Context &context) {
  if (!context.request.hasPath) {
    context.error = "rsrc needs the path of a file";
    return FAILED;
  }

  image::UdifImage udif;
  image::HfsDisk disk;
  Status status = OK;

  if (!openVolume(context, udif, disk, status))
    return status;

  Finder finder(context, disk.partitionSource(), disk.volume().blockSize());

  if (!disk.volume().walk(finder, context.error) || finder.failed)
    return FAILED;

  if (!finder.found) {
    context.error = "no such file";
    return FAILED;
  }

  return OK;
}

} // unnamed namespace

std::unique_ptr<Handler> createUdifHandler() {
  return std::unique_ptr<Handler>(new UdifHandler());
}

} // namespace handler
