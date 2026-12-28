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

#include "common/base/platform/platform.h"
#include "common/base/udif/trailer.h"
#include "common/formats/archive/range.h"
#include "common/formats/image/hfs-disk.h"
#include "common/formats/image/hfsplus.h"
#include "common/formats/image/partitions.h"
#include "common/formats/image/udif.h"
#include "handler/apfs.h"
#include "handler/chunks.h"
#include "handler/extract-session.h"
#include "handler/handler.h"
#include "handler/volume-visitors.h"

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

// A GUID partition table of a disk with sectors of 4096 bytes.
bool hasLargeSectorGpt(const archive::Source &disk) {
  uint8_t magic[8];
  std::string error;

  return disk.size() >= 4096 + sizeof(magic) &&
         disk.read(4096, magic, sizeof(magic), error) &&
         memcmp(magic, "EFI PART", sizeof(magic)) == 0;
}

// The trailer and the blocks of a UDIF image.
Status printImage(Context &context, const image::UdifImage &udif) {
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
  return OK;
}

// A UDIF image, or with 'raw' the disk of a file that has no container.
class UdifHandler : public Handler {
public:
  explicit UdifHandler(bool raw) : raw(raw) {}

  detect::Format format() const override {
    return raw ? detect::DISK : detect::UDIF;
  }

  Status info(Context &context) override;
  Status list(Context &context) override;
  Status cat(Context &context) override;
  Status extract(Context &context) override;
  Status dump(Context &context) override;
  Status bench(Context &context) override;
  Status rsrc(Context &context) override;

private:
  // The disk: 'udif' once it is open, or the file itself. Null after an
  // error.
  const archive::Source *openImage(Context &context,
                                   image::UdifImage &udif) const;

  bool openVolume(Context &context, image::UdifImage &udif,
                  image::HfsDisk &disk, ApfsCommand command,
                  Status &status) const;

  // Raw disks have no checksums to leave unchecked.
  void noteBlockChecksums(Context &context) const {
    if (!raw)
      context.output.notChecked("the CRC-32 of the blocks");
  }

  bool raw;
};

// True if the command goes on with the HFS+ volume of 'disk'. An image with
// APFS volumes and no HFS+ volume, or with --volume, runs the command on APFS
// and ends with 'status'.
bool UdifHandler::openVolume(Context &context, image::UdifImage &udif,
                             image::HfsDisk &disk, ApfsCommand command,
                             Status &status) const {
  const archive::Source *opened = openImage(context, udif);

  if (!opened) {
    status = FAILED;
    return false;
  }

  const archive::Source &source = *opened;
  const image::HfsDisk::Result result = disk.open(source, context.error);

  if (result != image::HfsDisk::OPENED &&
      result != image::HfsDisk::NO_VOLUME) {
    status = FAILED;
    return false;
  }

  std::vector<image::Partition> partitions;
  std::string error;
  const bool apfs = image::readPartitions(source, partitions, error) &&
                    hasApfs(source, partitions);
  const bool hfs = result == image::HfsDisk::OPENED;

  if (apfs && (!hfs || context.request.hasVolume)) {
    context.error.clear();
    status = runApfs(context, source, partitions, command);
    return false;
  }

  if (context.request.hasVolume) {
    context.error = "--volume: the image has no APFS volume";
    status = UNSUPPORTED;
    return false;
  }

  if (hfs) {
    if (apfs)
      context.output.printError("the image has an HFS+ and an APFS volume; "
                                "this is the HFS+ volume (--volume selects "
                                "an APFS volume)\n");

    return true;
  }

  context.error = hasLargeSectorGpt(source)
                      ? "a partition table with 4096 byte sectors is not "
                        "supported"
                      : "no HFS+ volume";
  status = UNSUPPORTED;
  return false;
}

const archive::Source *
UdifHandler::openImage(Context &context, image::UdifImage &udif) const {
  if (raw)
    return context.source;

  return udif.open(*context.source, context.error,
                   &context.unsupportedCompression)
             ? &udif
             : nullptr;
}

Status UdifHandler::info(Context &context) {
  image::UdifImage udif;
  const archive::Source *opened = openImage(context, udif);

  if (!opened)
    return FAILED;

  const archive::Source &source = *opened;
  io::Output &out = context.output;

  if (raw) {
    out.print("format: raw disk image\n");
    out.print("disk %llu bytes\n", big(source.size()));
  } else {
    const Status status = printImage(context, udif);

    if (status != OK)
      return status;
  }

  std::vector<image::Partition> partitions;

  if (!image::readPartitions(source, partitions, context.error))
    return FAILED;

  for (size_t i = 0; i < partitions.size(); i++) {
    const image::Partition &p = partitions[i];
    out.print("partition %llu: %s %s '%s' offset %llu size %llu\n", big(i),
              p.scheme.c_str(), p.type.c_str(), p.name.c_str(), big(p.offset),
              big(p.size));
  }

  const Status status = describeApfs(context, source, partitions,
                                     /*labels=*/true);

  if (status != OK)
    return status;

  if (hasLargeSectorGpt(source)) {
    context.error = "a partition table with 4096 byte sectors is not "
                    "supported";
    return UNSUPPORTED;
  }

  if (!raw) {
    out.checked("the block tables and the position of every block");
    out.notChecked("the CRC-32 of the data fork and of the blocks");
  }

  // --verify-signature has already listed the signature of the archive.
  if (!context.request.verifySignature)
    out.notChecked("the signature");

  return OK;
}

Status UdifHandler::list(Context &context) {
  image::UdifImage udif;
  image::HfsDisk disk;
  Status status = OK;

  if (!openVolume(context, udif, disk, APFS_LIST, status))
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

  noteBlockChecksums(context);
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

  if (!openVolume(context, udif, disk, APFS_CAT, status))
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

  noteBlockChecksums(context);
  return OK;
}

Status UdifHandler::extract(Context &context) {
  const unsigned threads = decoderThreads(context.request.jobs);
  // Room for the blocks that the workers decode ahead of the writing.
  image::UdifImage udif(
      threads > 1 ? (32u << 20) + static_cast<uint64_t>(threads) * (8u << 20)
                  : 32u << 20);
  image::HfsDisk disk;
  Status status = OK;

  if (!openVolume(context, udif, disk, APFS_EXTRACT, status))
    return status;

  ExtractSession session(context);

  if (!session.open())
    return FAILED;

  Extracter extracter(disk.volume(), session.extractor(), threads);
  std::string walkError;
  const bool walked = disk.volume().walk(extracter, walkError);
  extracter.finish();

  if (!walked || extracter.failed) {
    context.unsupportedCompression = extracter.unsupported;
    context.error = extracter.failed ? extracter.error : walkError;
    return FAILED;
  }

  noteBlockChecksums(context);
  return session.finish();
}

Status UdifHandler::dump(Context &context) {
  image::UdifImage udif;
  const archive::Source *source = openImage(context, udif);

  if (!source)
    return FAILED;

  std::vector<image::Partition> partitions;

  if (!image::readPartitions(*source, partitions, context.error))
    return FAILED;

  if (context.request.partition >= partitions.size()) {
    context.error = "no such partition";
    return FAILED;
  }

  const image::Partition &p = partitions[context.request.partition];
  archive::SliceSource slice(*source, p.offset, p.size);
  return archive::copyRange(slice, 0, slice.size(), context.output.out,
                            context.error)
             ? OK
             : FAILED;
}

// The threads take the next piece of 4 MiB of the disk until it is read.
Status UdifHandler::bench(Context &context) {
  image::UdifImage udif;
  const archive::Source *source = openImage(context, udif);

  if (!source)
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

        if (at >= source->size())
          return;

        const size_t size = static_cast<size_t>(
            std::min<uint64_t>(piece, source->size() - at));

        if (!source->read(at, buffer.data(), size, error)) {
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
      threadCount, seconds, source->size() / 1e6 / seconds, big(sum.load()),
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

  if (!openVolume(context, udif, disk, APFS_RSRC, status))
    return status;

  Finder finder(context, disk.volume());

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
  return std::unique_ptr<Handler>(new UdifHandler(false));
}

std::unique_ptr<Handler> createDiskHandler() {
  return std::unique_ptr<Handler>(new UdifHandler(true));
}

} // namespace handler
