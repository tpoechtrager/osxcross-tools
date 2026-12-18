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

// A program to look at disk images with src/image, for the comparisons with
// real images and other tools (tests/scripts/compare-image.py):
//
//   image-tool info <image.dmg>             tables, block types, partitions
//   image-tool dump <image.dmg> <n>         partition n (from 0) to stdout

#include <cstdio>
#include <cstring>
#include <map>
#include <string>

#include "extract/file-source.h"
#include "image/partitions.h"
#include "image/udif.h"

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

} // unnamed namespace

int main(int argc, char **argv) {
  if (argc < 3)
    return fail("usage: image-tool info|dump <image.dmg> [...]");

  const std::string command = argv[1];
  extract::FileSource file;
  std::string error;

  if (!file.open(argv[2], error))
    return fail(error);

  image::UdifImage udif;

  if (!udif.open(file, error))
    return fail(error);

  if (command == "info")
    return info(udif);

  if (command == "dump" && argc == 4)
    return dump(udif, static_cast<size_t>(atoi(argv[3])));

  return fail("unknown command");
}
