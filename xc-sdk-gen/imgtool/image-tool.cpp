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

// A program to look at disk images with common/formats/image, for the comparisons with
// real images and other tools (tests/scripts/compare-image.py):
//
//   image-tool info <image.dmg>             tables, block types, partitions
//   image-tool dump <image.dmg> <n>         partition n (from 0) to stdout
//   image-tool ls <image.dmg> [-s]          the files of the HFS+ volume:
//       path, type, mode, uid, gid, mtime, size, link inode, storage and,
//       with -s, the SHA-1 of the content (or the target of a link)
//   image-tool bench <image.dmg> <threads> reads the whole disk with that many
//       threads and prints the speed
//   image-tool rsrc <image.dmg> <path>      the raw resource fork of a file
//       that is compressed with decmpfs type 4, to stdout

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <string>

#include "common/crypto/crypto.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/image/hfsplus.h"
#include "common/formats/image/partitions.h"
#include "common/formats/image/udif.h"
#include "common/platform/platform.h"

namespace {

int fail(const std::string &text) {
  fprintf(stderr, "image-tool: %s\n", text.c_str());
  return 1;
}

const char *typeName(uint32_t type) {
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
  default:
    return "other";
  }
}

int info(const image::UdifImage &udif) {
  std::map<std::string, size_t> kinds;

  for (const image::UdifBlock &block : udif.blocks())
    kinds[typeName(block.type)]++;

  printf("disk %llu bytes, %zu tables, %zu blocks:",
         static_cast<unsigned long long>(udif.size()), udif.tables().size(),
         udif.blocks().size());

  for (const std::pair<const std::string, size_t> &kind : kinds)
    printf(" %s=%zu", kind.first.c_str(), kind.second);

  printf("\n");
  std::vector<image::Partition> partitions;
  std::string error;

  if (!image::readPartitions(udif, partitions, error))
    return fail(error);

  for (size_t i = 0; i < partitions.size(); i++) {
    const image::Partition &p = partitions[i];
    printf("partition %zu: %s %s '%s' offset %llu size %llu\n", i,
           p.scheme.c_str(), p.type.c_str(), p.name.c_str(),
           static_cast<unsigned long long>(p.offset),
           static_cast<unsigned long long>(p.size));
  }

  return 0;
}

int dump(const image::UdifImage &udif, size_t index) {
  std::vector<image::Partition> partitions;
  std::string error;

  if (!image::readPartitions(udif, partitions, error))
    return fail(error);

  if (index >= partitions.size())
    return fail("no such partition");

  archive::SliceSource slice(udif, partitions[index].offset,
                             partitions[index].size);
  std::vector<uint8_t> buffer(1u << 20);

  for (uint64_t pos = 0; pos < slice.size();) {
    const size_t part = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), slice.size() - pos));

    if (!slice.read(pos, buffer.data(), part, error))
      return fail(error);

    if (fwrite(buffer.data(), 1, part, stdout) != part)
      return fail("cannot write");

    pos += part;
  }

  return 0;
}

class Lister : public image::HfsVisitor {
public:
  Lister(const image::HfsVolume &volume, bool hash)
      : volume(volume), hash(hash), failed(false) {}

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
    } else if (hash && e.type == image::HfsEntry::FILE) {
      std::unique_ptr<crypto::Hasher> sha =
          crypto::getBackend().createHasher(crypto::SHA1);
      std::vector<uint8_t> buffer(1u << 20);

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

    printf("%s\t%s\t%o\t%u\t%u\t%lld\t%llu\t%u\t%s\t%s\n",
           e.path.c_str(), Types[e.type], e.mode, e.uid, e.gid,
           static_cast<long long>(e.mtime),
           static_cast<unsigned long long>(e.size), e.linkInode,
           Storage[e.storage], extra.c_str());
    return CONTINUE;
  }

  const image::HfsVolume &volume;
  bool hash;
  bool failed;
};

// The threads take the next piece of 4 MiB of the disk until it is read.
int bench(const image::UdifImage &udif, unsigned threadCount) {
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
  printf("%u threads: %.1f s, %.0f MB/s of disk (checksum %llu)%s\n",
         threadCount, seconds, udif.size() / 1e6 / seconds,
         static_cast<unsigned long long>(sum.load()),
         failures ? ", READ ERRORS" : "");
  return failures ? 1 : 0;
}

class Finder : public image::HfsVisitor {
public:
  Finder(const std::string &path, const archive::Source &volume,
         uint32_t blockSize)
      : path(path), volume(volume), blockSize(blockSize), found(false) {}

  Action entry(const image::HfsEntry &e) override {
    if (e.path != path)
      return CONTINUE;

    found = true;
    uint64_t left = e.rsrcSize;
    std::string error;

    for (const image::HfsExtent &extent : e.rsrcExtents) {
      std::vector<uint8_t> buffer(static_cast<size_t>(std::min<uint64_t>(
          left, static_cast<uint64_t>(extent.count) * blockSize)));

      if (!volume.read(static_cast<uint64_t>(extent.start) * blockSize,
                       buffer.data(), buffer.size(), error) ||
          fwrite(buffer.data(), 1, buffer.size(), stdout) != buffer.size())
        break;

      left -= buffer.size();
    }

    return STOP;
  }

  std::string path;
  const archive::Source &volume;
  uint32_t blockSize;
  bool found;
};

int rsrc(const image::UdifImage &udif, const std::string &path) {
  std::vector<image::Partition> partitions;
  std::string error;

  if (!image::readPartitions(udif, partitions, error))
    return fail(error);

  for (const image::Partition &p : partitions) {
    archive::SliceSource slice(udif, p.offset, p.size);
    image::HfsVolume volume;

    if (!volume.open(slice, error))
      continue;

    Finder finder(path, slice, volume.blockSize());

    if (!volume.walk(finder, error))
      return fail(error);

    return finder.found ? 0 : fail("no such file");
  }

  return fail("no HFS+ volume");
}

int list(const image::UdifImage &udif, bool hash) {
  std::vector<image::Partition> partitions;
  std::string error;

  if (!image::readPartitions(udif, partitions, error))
    return fail(error);

  for (const image::Partition &p : partitions) {
    archive::SliceSource slice(udif, p.offset, p.size);
    image::HfsVolume volume;

    if (!volume.open(slice, error))
      continue;

    fprintf(stderr, "volume '%s'%s, blocks of %u bytes\n",
            volume.volumeName().c_str(),
            volume.isCaseSensitive() ? " (HFSX)" : "", volume.blockSize());
    Lister lister(volume, hash);

    if (!volume.walk(lister, error))
      return fail(error);

    return lister.failed ? 2 : 0;
  }

  return fail("no HFS+ volume");
}

} // unnamed namespace

int main(int argc, char **argv) {
  if (argc < 3)
    return fail("usage: image-tool info|dump <image.dmg> [...]");

  const std::string command = argv[1];
  archive::FileSource file;
  std::string error;

  if (!file.open(argv[2], error))
    return fail(error);

  image::UdifImage udif;

  if (!udif.open(file, error))
    return fail(error);

  if (command == "info")
    return info(udif);

  if (command == "bench" && argc == 4)
    return bench(udif, static_cast<unsigned>(atoi(argv[3])));

  if (command == "rsrc" && argc == 4)
    return rsrc(udif, argv[3]);

  if (command == "ls")
    return list(udif, argc > 3 && strcmp(argv[3], "-s") == 0);

  if (command == "dump" && argc == 4)
    return dump(udif, static_cast<size_t>(atoi(argv[3])));

  return fail("unknown command");
}
