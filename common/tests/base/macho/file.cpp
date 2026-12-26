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

#include "common/base/macho/file.h"

#include <cstdlib>

#include "common/tests/harness/macho-fixtures.h"
#include "common/base/macho/macho.h"
#include "test-framework/test.h"

namespace {

// "x86_64:4096:21504:12,arm64:..." from the manifest.
std::vector<std::vector<std::string>> expectedSlices(const std::string &name) {
  std::vector<std::vector<std::string>> slices;
  const std::string text = harness::machoInfo(name, "slices");
  size_t start = 0;

  while (start <= text.size()) {
    size_t end = text.find(',', start);

    if (end == std::string::npos)
      end = text.size();

    std::vector<std::string> fields;
    const std::string entry = text.substr(start, end - start);
    size_t pos = 0;

    while (pos <= entry.size()) {
      size_t colon = entry.find(':', pos);

      if (colon == std::string::npos)
        colon = entry.size();

      fields.push_back(entry.substr(pos, colon - pos));
      pos = colon + 1;
    }

    slices.push_back(fields);
    start = end + 1;
  }

  return slices;
}

uint64_t number(const std::string &text) {
  return strtoull(text.c_str(), nullptr, 10);
}

} // unnamed namespace

TEST("a thin file is one slice") {
  const util::Bytes data = harness::readMachO("arm64-exe");
  macho::Container container;
  std::string error;
  REQUIRE(macho::isMachO(data));
  REQUIRE(macho::parseContainer(data, container, error));
  CHECK(!container.fat);
  REQUIRE(container.slices.size() == 1);
  CHECK_EQ(container.slices[0].cpuType, macho::CPUTypeARM64);
  CHECK_EQ(container.slices[0].offset, 0u);
  CHECK_EQ(container.slices[0].size, data.size());
  CHECK(macho::assemble(container, {data}) == data);
}

TEST("a big-endian thin file is one slice") {
  struct Case {
    const char *name;
    uint32_t cpuType;
    uint32_t cpuSubtype;
    const char *arch;
  };

  const Case cases[] = {{"ppc-exe", 18, 0, "ppc"},
                        {"ppc970-exe", 18, 100, "ppc970"},
                        {"ppc64-exe", 0x01000012, 0, "ppc64"},
                        {"ppc64-dylib", 0x01000012, 0, "ppc64"}};

  for (const Case &c : cases) {
    ut::Context context(c.name);
    const util::Bytes data = harness::readMachO(c.name);
    macho::Container container;
    std::string error;
    REQUIRE(macho::isMachO(data));
    REQUIRE(macho::parseContainer(data, container, error));
    CHECK(!container.fat);
    REQUIRE(container.slices.size() == 1);
    CHECK_EQ(container.slices[0].cpuType, c.cpuType);
    CHECK_EQ(container.slices[0].cpuSubtype, c.cpuSubtype);
    CHECK_EQ(container.slices[0].size, data.size());
    CHECK_EQ(macho::getArchName(c.cpuType, c.cpuSubtype), c.arch);
  }

  // Thin files with 16 bytes: truncated in both widths.
  const util::Bytes cut = {0xfe, 0xed, 0xfa, 0xce, 0, 0, 0, 18,
                           0,    0,    0,    0,    0, 0, 0, 2};
  macho::Container container;
  std::string error;
  CHECK(!macho::parseContainer(cut, container, error));
  CHECK_EQ(error, "the Mach-O header is truncated");
}

TEST("the slices of universal files") {
  for (const char *name :
       {"universal", "universal3", "universal64", "universal-ios",
        "universal-ppc", "universal-i386-ppc", "universal-ppc-ppc64",
        "universal64-ppc64"}) {
    ut::Context context(name);
    const util::Bytes data = harness::readMachO(name);
    macho::Container container;
    std::string error;
    REQUIRE(macho::isMachO(data));
    REQUIRE(macho::parseContainer(data, container, error));
    CHECK(container.fat);
    CHECK_EQ(container.fat64, harness::machoInfo(name, "fat64") == "1");

    const auto expected = expectedSlices(name);
    REQUIRE(container.slices.size() == expected.size());

    for (size_t i = 0; i < expected.size(); ++i) {
      const macho::Slice &slice = container.slices[i];
      CHECK_EQ(macho::getArchName(slice.cpuType, slice.cpuSubtype),
               expected[i][0]);
      CHECK_EQ(slice.offset, number(expected[i][1]));
      CHECK_EQ(slice.size, number(expected[i][2]));
      CHECK_EQ(slice.align, number(expected[i][3]));
    }

  }
}

TEST("written again, every slice starts at a multiple of 16 KiB") {
  const util::Bytes data = harness::readMachO("universal");
  macho::Container container;
  std::string error;
  REQUIRE(macho::parseContainer(data, container, error));

  std::vector<util::Bytes> slices;

  for (const macho::Slice &slice : container.slices)
    slices.push_back(util::Bytes(data.begin() + slice.offset,
                                 data.begin() + slice.offset + slice.size));

  // The x86_64 slice has 2^12 in the fixture. Apple's codesign puts the
  // first slice at 16 KiB and the others at the next multiple of 16 KiB,
  // with the alignment 2^14, and ends the file with the last slice.
  slices[0].resize(0x5000 + 1, 0xaa);
  const util::Bytes out = macho::assemble(container, slices);
  macho::Container result;
  REQUIRE(macho::parseContainer(out, result, error));
  REQUIRE(result.slices.size() == 2);
  CHECK_EQ(result.slices[0].offset, 0x4000u);
  CHECK_EQ(result.slices[0].size, slices[0].size());
  CHECK_EQ(result.slices[0].align, 14u);
  CHECK_EQ(result.slices[1].offset, 0xc000u);
  CHECK_EQ(result.slices[1].align, 14u);
  CHECK_EQ(out.size(), 0xc000u + slices[1].size());
  CHECK(util::Bytes(out.begin() + 0x4000, out.begin() + 0x9001) ==
        slices[0]);
  CHECK(util::Bytes(out.begin() + 0x9001, out.begin() + 0xc000) ==
        util::Bytes(0xc000 - 0x9001, 0));
  CHECK(util::Bytes(out.begin() + result.slices[1].offset, out.end()) ==
        slices[1]);
}

TEST("the order of PowerPC and x86 architectures") {
  const util::Bytes data = harness::readMachO("universal-ppc-ppc64");
  macho::Container container;
  std::string error;
  REQUIRE(macho::parseContainer(data, container, error));
  REQUIRE(container.slices.size() == 4);
  std::vector<std::string> names;

  // By CPU type: i386 (7), ppc (18), x86_64 (0x01000007), ppc64
  // (0x01000012).
  for (size_t index : macho::getSliceOrder(container, false))
    names.push_back(macho::getArchName(container.slices[index].cpuType,
                                       container.slices[index].cpuSubtype));

  CHECK(names == std::vector<std::string>({"i386", "ppc", "x86_64", "ppc64"}));
}

TEST("the order of the architectures") {
  macho::Container container;
  container.fat = true;

  for (const auto &arch : {std::make_pair(macho::CPUTypeARM64, 0u),
                           std::make_pair(macho::CPUTypeX8664, 3u),
                           std::make_pair(macho::CPUTypeARM64, 0x80000002u),
                           std::make_pair(macho::CPUTypeX86, 3u)}) {
    macho::Slice slice;
    slice.cpuType = arch.first;
    slice.cpuSubtype = arch.second;
    container.slices.push_back(slice);
  }

  // Apple's codesign on macOS 26 listed i386, x86_64, arm64e, arm64.
  CHECK(macho::getSliceOrder(container, /*nativeFirst=*/false) ==
        std::vector<size_t>({3, 1, 2, 0}));

  const std::vector<size_t> native =
      macho::getSliceOrder(container, /*nativeFirst=*/true);
#if defined(__x86_64__) || defined(__i386__)
  CHECK(native == std::vector<size_t>({1, 3, 2, 0}));
#elif defined(__aarch64__) || defined(__arm__)
  CHECK(native == std::vector<size_t>({2, 3, 1, 0}));
#endif

  container.slices.resize(1);
  CHECK(macho::getSliceOrder(container, /*nativeFirst=*/true) ==
        std::vector<size_t>({0}));
}

TEST("files that are not Mach-O") {
  struct Case {
    const char *name;
    util::Bytes data;
    bool magic; // isMachO() is true
    const char *error;
  };

  // A Java class file starts with 0xcafebabe, too, followed by its version.
  const util::Bytes java = {0xca, 0xfe, 0xba, 0xbe, 0x00, 0x00, 0x00, 0x34};
  const util::Bytes shortBigEndian = {0xfe, 0xed, 0xfa, 0xcf, 0, 0, 0, 7,
                                      0,    0,    0,    3,    0, 0, 0, 2};
  util::Bytes truncatedFat = {0xca, 0xfe, 0xba, 0xbe, 0, 0, 0, 2};
  truncatedFat.resize(20, 0);
  util::Bytes outside = {0xca, 0xfe, 0xba, 0xbe, 0, 0, 0, 1,
                         1,    0,    0,    7,    0, 0, 0, 3,
                         0,    0,    0x10, 0,    0, 0, 0x10, 0,
                         0,    0,    0,    12};

  const Case cases[] = {
      {"empty", util::Bytes(), false,
       "the file is too small for a Mach-O file"},
      {"text", util::toBytes("#!/bin/sh\necho hi\n"), false,
       "not a Mach-O file"},
      {"java", java, false, "not a Mach-O file"},
      {"truncated big-endian", shortBigEndian, true,
       "the Mach-O header is truncated"},
      {"truncated fat", truncatedFat, true,
       "the header of the universal file is truncated"},
      {"outside", outside, true,
       "architecture x86_64 is outside of the universal file"},
  };

  for (const Case &c : cases) {
    ut::Context context(c.name);
    macho::Container container;
    std::string error;
    CHECK_EQ(macho::isMachO(c.data), c.magic);
    CHECK(!macho::parseContainer(c.data, container, error));
    CHECK_EQ(error, c.error);
  }
}

TEST("overlapping slices are an error") {
  util::Bytes data = harness::readMachO("universal");
  // The second slice starts where the first one does.
  util::writeBE32(data.data() + 8 + 20 + 8, util::readBE32(data.data() + 16));
  macho::Container container;
  std::string error;
  CHECK(!macho::parseContainer(data, container, error));
  CHECK_EQ(error, "the architectures of the universal file overlap");
}

TEST("universal files with 32-bit entries end below 4 GiB") {
  macho::Container container;
  container.fat = true;
  std::string error;

  // The second slice starts at the first multiple of 16 KiB after the first.
  CHECK(macho::checkSliceSizes(container, {0xffff8000ULL, 100}, error));
  CHECK(!macho::checkSliceSizes(container, {0xffffc001ULL, 100}, error));
  CHECK_EQ(error,
           "the universal file would be too large for its 32-bit header");
  CHECK(!macho::checkSliceSizes(container, {0x100000000ULL}, error));

  // Nor may a slice end above 4 GiB. The first one starts at 16 KiB.
  CHECK(macho::checkSliceSizes(container, {0xffffbfffULL}, error));
  CHECK(!macho::checkSliceSizes(container, {0xffffc000ULL}, error));
  CHECK(macho::checkSliceSizes(container, {0x7fff8000ULL, 0x7fffffffULL},
                               error));
  CHECK(!macho::checkSliceSizes(container, {0x7fffc000ULL, 0x80000000ULL},
                                error));

  container.fat64 = true;
  CHECK(macho::checkSliceSizes(container, {0xffffc001ULL, 100}, error));
}

TEST("parseContainerHeader needs only the header and the size of the file") {
  // A universal header with two slices of a file of 40000 bytes.
  util::Bytes header = {0xca, 0xfe, 0xba, 0xbe, 0, 0, 0, 2};
  const uint32_t entries[2][5] = {{0x01000007, 3, 16384, 1000, 14},
                                  {0x0100000c, 0, 32768, 7232, 14}};

  for (const auto &entry : entries) {
    for (const uint32_t value : entry) {
      for (int shift = 24; shift >= 0; shift -= 8)
        header.push_back(static_cast<uint8_t>(value >> shift));
    }
  }

  macho::Container container;
  std::string error;
  REQUIRE(macho::parseContainerHeader(header.data(), header.size(), 40000,
                                      container, error));
  REQUIRE(container.slices.size() == 2u);
  CHECK_EQ(container.slices[1].offset, 32768u);
  CHECK_EQ(container.slices[1].size, 7232u);
  // The same slices do not fit into a file that is one byte shorter.
  CHECK(!macho::parseContainerHeader(header.data(), header.size(), 39999,
                                     container, error));
  CHECK_CONTAINS(error, "is outside of the universal file");
  CHECK(!macho::parseContainerHeader(header.data(), 40, 40000, container,
                                     error));
  CHECK_EQ(error, "the header of the universal file is truncated");

  // A thin header: the whole file is its slice.
  const util::Bytes thin = {0xcf, 0xfa, 0xed, 0xfe, 7, 0, 0, 1, 3, 0, 0, 0,
                            2,    0,    0,    0,    0, 0, 0, 0, 0, 0, 0, 0,
                            0,    0,    0,    0,    0, 0, 0, 0};
  REQUIRE(macho::parseContainerHeader(thin.data(), thin.size(), 123456,
                                      container, error));
  CHECK(!container.fat);
  CHECK_EQ(container.slices[0].size, 123456u);
  CHECK_EQ(container.slices[0].cpuType, 0x01000007u);
}
