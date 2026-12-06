/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "macho/image.h"

#include "harness/fixtures.h"
#include "macho/macho.h"
#include "test-framework/test.h"

TEST("the header and the segments of every fixture") {
  for (const std::string &name : harness::signableMachOs()) {
    ut::Context context(name);
    const util::Bytes data = harness::readMachO(name);
    macho::Image image;
    std::string error;
    REQUIRE(macho::parseImage(data, image, error));
    CHECK_EQ(image.is64, harness::machoNumber(name, "is64") == 1);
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
    CHECK(image.findSegment("__NOTHING") == nullptr);

    REQUIRE(image.buildVersions.size() ==
            harness::machoNumber(name, "platforms"));
    CHECK_EQ(image.getPlatform(), harness::machoNumber(name, "platform"));
    CHECK_EQ(image.buildVersions[0].minOS,
             harness::machoNumber(name, "minos"));
    CHECK_EQ(image.buildVersions[0].sdk, harness::machoNumber(name, "sdk"));
  }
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

  util::Bytes truncated(good.begin(), good.begin() + 20);
  CHECK(!macho::parseImage(truncated, image, error));
  CHECK_EQ(error, "the Mach-O header is truncated");

  CHECK(!macho::parseImage(harness::readMachO("universal"), image, error));
  CHECK_EQ(error, "not a thin Mach-O file");
}
