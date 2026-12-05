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

#include "macho/edit.h"

#include <algorithm>

#include "framework/test.h"
#include "harness/fixtures.h"
#include "macho/image.h"
#include "macho/macho.h"

TEST("room for a signature, and its removal") {
  for (const std::string &name : harness::signableMachOs()) {
    ut::Context context(name);
    const util::Bytes original = harness::readMachO(name);
    const uint64_t size = harness::machoNumber(name, "size");
    const uint64_t commandsEnd = harness::machoNumber(name, "commands_end");
    const uint64_t linkeditOffset =
        harness::machoNumber(name, "linkedit_offset");
    const uint64_t page = harness::machoNumber(name, "vmpage");

    util::Bytes data = original;
    uint32_t offset = 0;
    std::string error;
    REQUIRE(macho::reserveSignature(data, 1000, offset, error));
    CHECK_EQ(offset, util::alignUp(size, 16));
    CHECK_EQ(data.size(), offset + 1000u);

    // The new load command follows the others.
    CHECK_EQ(util::readLE32(data.data() + commandsEnd),
             macho::LCCodeSignature);
    CHECK_EQ(util::readLE32(data.data() + commandsEnd + 4), 16u);
    CHECK_EQ(util::readLE32(data.data() + commandsEnd + 8), offset);
    CHECK_EQ(util::readLE32(data.data() + commandsEnd + 12), 1000u);
    CHECK_EQ(util::readLE32(data.data() + 16),
             harness::machoNumber(name, "ncmds") + 1);

    macho::Image image;
    REQUIRE(macho::parseImage(data, image, error));
    CHECK(image.hasSignature);
    CHECK_EQ(image.signatureOffset, offset);
    const macho::Segment *linkedit = image.findSegment("__LINKEDIT");
    REQUIRE(linkedit != nullptr);
    CHECK_EQ(linkedit->fileSize, offset + 1000u - linkeditOffset);
    CHECK_EQ(linkedit->vmSize, util::alignUp(linkedit->fileSize, page));

    // A second reservation keeps the place of the first one.
    REQUIRE(macho::reserveSignature(data, 3000, offset, error));
    CHECK_EQ(offset, util::alignUp(size, 16));
    CHECK_EQ(data.size(), offset + 3000u);
    CHECK_EQ(util::readLE32(data.data() + 16),
             harness::machoNumber(name, "ncmds") + 1);

    // The padding before the signature stays in __LINKEDIT, so the file is
    // the one before if its size was a multiple of 16.
    REQUIRE(macho::removeSignature(data, error));
    REQUIRE(macho::parseImage(data, image, error));
    linkedit = image.findSegment("__LINKEDIT");
    REQUIRE(linkedit != nullptr);
    CHECK_EQ(data.size(), util::alignUp(size, 16));
    CHECK_EQ(linkedit->fileSize, data.size() - linkeditOffset);

    if (size % 16 == 0)
      CHECK(data == original);
    else
      CHECK(std::equal(original.begin() + linkeditOffset, original.end(),
                       data.begin() + linkeditOffset));
  }
}

TEST("the load commands after LC_CODE_SIGNATURE move up") {
  util::Bytes data = harness::readMachO("arm64-exe");
  const uint64_t commandsEnd = harness::machoNumber("arm64-exe",
                                                    "commands_end");
  uint32_t offset = 0;
  std::string error;
  REQUIRE(macho::reserveSignature(data, 64, offset, error));

  // Swap LC_CODE_SIGNATURE with the LC_BUILD_VERSION before it, which has
  // 24 bytes, so that a command follows it.
  const size_t build = commandsEnd - 24;
  util::Bytes commands(data.begin() + build, data.begin() + commandsEnd + 16);
  util::Bytes swapped(commands.begin() + 24, commands.end());
  swapped.insert(swapped.end(), commands.begin(), commands.begin() + 24);
  std::copy(swapped.begin(), swapped.end(), data.begin() + build);

  REQUIRE(macho::removeSignature(data, error));
  CHECK(data == harness::readMachO("arm64-exe"));
}

TEST("files without room or with data after __LINKEDIT") {
  uint32_t offset = 0;
  std::string error;

  util::Bytes data = harness::readMachO("arm64-noroom");
  CHECK(!macho::reserveSignature(data, 100, offset, error));
  CHECK_CONTAINS(error, "there is no room for LC_CODE_SIGNATURE");
  CHECK(data == harness::readMachO("arm64-noroom"));

  data = harness::readMachO("arm64-exactroom");
  CHECK(macho::reserveSignature(data, 100, offset, error));

  data = harness::readMachO("arm64-trailing");
  CHECK(!macho::reserveSignature(data, 100, offset, error));
  CHECK_EQ(error, "__LINKEDIT does not end at the end of the file");

  data = harness::readMachO("arm64-exe");
  CHECK(!macho::removeSignature(data, error));
  CHECK_EQ(error, "the file has no code signature");
}

TEST("a signature that is not at the end of the file") {
  util::Bytes data = harness::readMachO("arm64-exe");
  uint32_t offset = 0;
  std::string error;
  REQUIRE(macho::reserveSignature(data, 64, offset, error));
  data.push_back(0);

  CHECK(!macho::removeSignature(data, error));
  CHECK_EQ(error, "the code signature is not at the end of the file");
  CHECK(!macho::reserveSignature(data, 64, offset, error));
  CHECK_EQ(error, "the code signature is not at the end of the file");
}
