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

#include "common/base/macho/image.h"

#include <algorithm>

#include "common/tests/harness/macho-fixtures.h"
#include "common/base/macho/macho.h"
#include "test-framework/test.h"

TEST("parseImage reads a slice from a pointer and a length") {
  for (const std::string &name : harness::signableMachOs()) {
    ut::Context context(name);
    const util::Bytes data = harness::readMachO(name);
    macho::Image expected, image;
    std::string error;
    REQUIRE(macho::parseImage(data, expected, error));

    // The slice lies inside a larger buffer, as in a universal file.
    util::Bytes buffer(100, 0xff);
    buffer.insert(buffer.end(), data.begin(), data.end());
    buffer.resize(buffer.size() + 100, 0xff);
    REQUIRE(macho::parseImage(buffer.data() + 100, data.size(), image, error));
    CHECK_EQ(image.cpuType, expected.cpuType);
    CHECK_EQ(image.fileType, expected.fileType);
    CHECK_EQ(image.commandsSize, expected.commandsSize);
    CHECK_EQ(image.segments.size(), expected.segments.size());
    CHECK_EQ(image.hasSignature, expected.hasSignature);

    // The length limits what is read, not the buffer behind it.
    CHECK(!macho::parseImage(buffer.data() + 100,
                             expected.headerSize + expected.commandsSize - 1,
                             image, error));
  }
}

TEST("the header and the segments of every fixture") {
  for (const std::string &name : harness::signableMachOs()) {
    ut::Context context(name);
    const util::Bytes data = harness::readMachO(name);
    macho::Image image;
    std::string error;
    REQUIRE(macho::parseImage(data, image, error));
    CHECK_EQ(image.is64, harness::machoNumber(name, "is64") == 1);
    CHECK_EQ(image.bigEndian, harness::machoNumber(name, "bigendian") == 1);
    CHECK_EQ(image.cpuType, harness::machoNumber(name, "cputype"));
    CHECK_EQ(image.cpuSubtype, harness::machoNumber(name, "cpusubtype"));
    CHECK_EQ(image.fileType, harness::machoNumber(name, "filetype"));
    CHECK_EQ(image.commandCount, harness::machoNumber(name, "ncmds"));
    CHECK_EQ(image.headerSize + image.commandsSize,
             harness::machoNumber(name, "commands_end"));
    CHECK_EQ(image.firstContentOffset,
             harness::machoNumber(name, "first_content"));
    CHECK(!image.hasSignature);
    CHECK(image.hasUUID);

    const macho::Segment *linkedit = image.findSegment("__LINKEDIT");
    REQUIRE(linkedit != nullptr);
    CHECK_EQ(linkedit->fileOffset,
             harness::machoNumber(name, "linkedit_offset"));
    CHECK_EQ(linkedit->fileSize, harness::machoNumber(name, "linkedit_size"));
    const macho::Segment *text = image.findSegment("__TEXT");
    REQUIRE(text != nullptr);
    CHECK_EQ(text->fileOffset, 0u);
    CHECK_EQ(text->fileSize, harness::machoNumber(name, "text_size"));
    CHECK_EQ(text->vmAddress, harness::machoNumber(name, "text_vmaddr"));
    CHECK(image.findSegment("__NOTHING") == nullptr);

    REQUIRE(image.buildVersions.size() ==
            harness::machoNumber(name, "platforms"));
    CHECK_EQ(image.getPlatform(), harness::machoNumber(name, "platform"));

    if (!image.buildVersions.empty()) {
      CHECK_EQ(image.buildVersions[0].minOS,
               harness::machoNumber(name, "minos"));
      CHECK_EQ(image.buildVersions[0].sdk, harness::machoNumber(name, "sdk"));
    }
  }
}

TEST("big-endian files are decoded from their raw bytes") {
  // The bytes of the 32-bit PowerPC executable, from <mach-o/loader.h>:
  // magic, CPU_TYPE_POWERPC, CPU_SUBTYPE_POWERPC_ALL, MH_EXECUTE.
  const util::Bytes ppc = harness::readMachO("ppc-exe");
  const uint8_t header[16] = {0xfe, 0xed, 0xfa, 0xce, 0, 0, 0, 18,
                              0,    0,    0,    0,    0, 0, 0, 2};
  REQUIRE(ppc.size() > 28);
  CHECK(std::equal(header, header + 16, ppc.begin()));
  macho::Image image;
  std::string error;
  REQUIRE(macho::parseImage(ppc, image, error));
  CHECK(image.bigEndian);
  CHECK(!image.is64);
  CHECK_EQ(image.cpuType, macho::CPUTypePPC);
  CHECK_EQ(image.cpuSubtype, macho::CPUSubtypePPCAll);
  CHECK_EQ(image.fileType, macho::FileTypeExecute);
  CHECK_EQ(image.headerSize, 28u);
  // LC_VERSION_MIN_MACOSX 10.4, SDK 10.4.11 of a Mac OS X 10.4 program.
  REQUIRE(image.buildVersions.size() == 1);
  CHECK_EQ(image.buildVersions[0].platform, macho::PlatformMacOS);
  CHECK_EQ(image.buildVersions[0].minOS, 0x000a0400u);
  CHECK_EQ(image.buildVersions[0].sdk, 0x000a040bu);

  const util::Bytes ppc64 = harness::readMachO("ppc64-dylib");
  const uint8_t header64[16] = {0xfe, 0xed, 0xfa, 0xcf, 0x01, 0, 0, 0x12,
                                0,    0,    0,    0,    0,    0, 0, 6};
  REQUIRE(ppc64.size() > 32);
  CHECK(std::equal(header64, header64 + 16, ppc64.begin()));
  REQUIRE(macho::parseImage(ppc64, image, error));
  CHECK(image.bigEndian);
  CHECK(image.is64);
  CHECK_EQ(image.cpuType, macho::CPUTypePPC64);
  CHECK_EQ(image.fileType, macho::FileTypeDylib);
  CHECK_EQ(image.headerSize, 32u);
  const macho::Segment *text = image.findSegment("__TEXT");
  REQUIRE(text != nullptr);
  // Above 4 GiB, so that a truncation to 32 bits shows.
  CHECK_EQ(text->vmAddress, 0x123450000ull);
  REQUIRE(text->sections.size() == 1);
  CHECK_EQ(text->sections[0].address,
           0x123450000ull + text->sections[0].offset);
  CHECK_EQ(text->sections[0].name, "__text");
  CHECK_EQ(text->sections[0].flags, 0x80000400u);

  // The same program without any version command.
  REQUIRE(macho::parseImage(harness::readMachO("ppc-noversion"), image,
                            error));
  CHECK(image.buildVersions.empty());
  CHECK_EQ(image.getPlatform(), 0u);
}

TEST("the embedded Info.plist") {
  const util::Bytes data = harness::readMachO("arm64-infoplist");
  macho::Image image;
  std::string error;
  REQUIRE(macho::parseImage(data, image, error));
  REQUIRE(image.infoPlistSize > 0);
  const std::string plist(data.begin() + image.infoPlistOffset,
                          data.begin() + image.infoPlistOffset +
                              image.infoPlistSize);
  CHECK_EQ(plist.compare(0, 5, "<?xml"), 0);
  CHECK_CONTAINS(plist, "<string>com.example.tool</string>");
  CHECK_EQ(plist.substr(plist.size() - 9), "</plist>\n");

  REQUIRE(macho::parseImage(harness::readMachO("arm64-exe"), image, error));
  CHECK_EQ(image.infoPlistSize, 0u);

  const util::Bytes ppc = harness::readMachO("ppc-infoplist");
  REQUIRE(macho::parseImage(ppc, image, error));
  REQUIRE(image.infoPlistSize > 0);
  CHECK_EQ(std::string(ppc.begin() + image.infoPlistOffset,
                       ppc.begin() + image.infoPlistOffset + 5),
           "<?xml");
}

TEST("zero-fill sections have no file offset") {
  const util::Bytes data = harness::readMachO("arm64-bss");
  macho::Image image;
  std::string error;
  REQUIRE(macho::parseImage(data, image, error));
  const macho::Segment *segment = image.findSegment("__DATA");
  REQUIRE(segment != nullptr);
  REQUIRE(segment->sections.size() == 2);
  CHECK_EQ(segment->sections[1].name, "__bss");
  CHECK_EQ(segment->sections[1].offset, 0u);
  CHECK_EQ(segment->sections[1].size, 0x10000u);
}

TEST("only one LC_CODE_SIGNATURE") {
  util::Bytes data = harness::readMachO("x86_64-exe");
  macho::Image image;
  std::string error;

  for (int count = 1; count <= 2; ++count) {
    REQUIRE(macho::parseImage(data, image, error));
    const size_t pos = image.headerSize + image.commandsSize;
    REQUIRE(pos + 16 <= image.firstContentOffset);
    util::writeLE32(data.data() + pos, 0x1d);
    util::writeLE32(data.data() + pos + 4, 16);
    util::writeLE32(data.data() + 16, image.commandCount + 1);
    util::writeLE32(data.data() + 20, image.commandsSize + 16);
    CHECK_EQ(macho::parseImage(data, image, error), count == 1);
  }

  CHECK_EQ(error, "more than one LC_CODE_SIGNATURE");
}

TEST("damaged load commands are errors") {
  const util::Bytes good = harness::readMachO("x86_64-exe");
  macho::Image image;
  std::string error;

  struct Case {
    const char *name;
    size_t offset; // of a 32-bit value to change
    uint32_t value;
    const char *error;
  };

  // The first load command is __PAGEZERO at 32, __TEXT follows at 104.
  const Case cases[] = {
      {"sizeofcmds", 20, 0x7fffffff,
       "the load commands do not fit into the file"},
      {"ncmds", 16, 100, "the load commands do not fit into their size"},
      {"cmdsize 0", 36, 0, "load command 0 has an invalid size"},
      {"cmdsize odd", 36, 73, "load command 0 has an invalid size"},
      {"segment outside", 104 + 40, 0x7fff0000,
       "segment __TEXT is outside of the file"},
      {"too many sections", 104 + 64, 50,
       "the sections of segment __TEXT do not fit into its load command"},
  };

  for (const Case &c : cases) {
    ut::Context context(c.name);
    util::Bytes data = good;
    util::writeLE32(data.data() + c.offset, c.value);
    CHECK(!macho::parseImage(data, image, error));
    CHECK_EQ(error, c.error);
  }

  // The same damage in a big-endian file, with the values in its byte
  // order. It has the layout of the file above.
  const util::Bytes goodBE = harness::readMachO("ppc64-exe");

  for (const Case &c : cases) {
    ut::Context context(std::string("big-endian ") + c.name);
    util::Bytes data = goodBE;
    util::writeBE32(data.data() + c.offset, c.value);
    CHECK(!macho::parseImage(data, image, error));
    CHECK_EQ(error, c.error);
  }

  // Commands that were swapped as if the file were little-endian.
  util::Bytes swapped = goodBE;
  util::writeLE32(swapped.data() + 20, util::readBE32(goodBE.data() + 20));
  CHECK(!macho::parseImage(swapped, image, error));
  swapped = goodBE;
  util::writeLE32(swapped.data() + 36, util::readBE32(goodBE.data() + 36));
  CHECK(!macho::parseImage(swapped, image, error));
  CHECK_EQ(error, "load command 0 has an invalid size");

  for (const char *name : {"ppc-exe", "ppc64-exe"}) {
    ut::Context context(name);
    const util::Bytes whole = harness::readMachO(name);
    const size_t headerSize = whole[3] == 0xcf ? 32 : 28;

    for (const size_t length : {size_t(3), size_t(20), headerSize - 1}) {
      util::Bytes cut(whole.begin(), whole.begin() + length);
      CHECK(!macho::parseImage(cut, image, error));
      CHECK_EQ(error, "the Mach-O header is truncated");
    }

    // The load commands stop in the middle of the file.
    util::Bytes cut(whole.begin(), whole.begin() + headerSize + 40);
    CHECK(!macho::parseImage(cut, image, error));
  }

  util::Bytes truncated(good.begin(), good.begin() + 20);
  CHECK(!macho::parseImage(truncated, image, error));
  CHECK_EQ(error, "the Mach-O header is truncated");

  CHECK(!macho::parseImage(harness::readMachO("universal"), image, error));
  CHECK_EQ(error, "not a thin Mach-O file");
}
