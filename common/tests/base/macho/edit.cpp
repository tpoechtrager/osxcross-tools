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

#include "common/base/macho/edit.h"

#include <algorithm>

#include "common/tests/harness/macho-fixtures.h"
#include "common/base/macho/image.h"
#include "common/base/macho/macho.h"
#include "test-framework/test.h"

namespace {

// The data with another size of __LINKEDIT in memory.
util::Bytes withLinkeditVMSize(util::Bytes data, uint64_t vmSize) {
  macho::Image image;
  std::string error;
  REQUIRE(macho::parseImage(data, image, error));
  const macho::Segment *linkedit = image.findSegment("__LINKEDIT");
  REQUIRE(linkedit != nullptr);
  uint8_t *p = data.data() + linkedit->commandOffset;

  if (image.is64)
    macho::write64(p + 32, vmSize, image.bigEndian);
  else
    macho::write32(p + 28, static_cast<uint32_t>(vmSize), image.bigEndian);

  return data;
}

} // unnamed namespace

TEST("room for a signature, and its removal") {
  for (const std::string &name : harness::signableMachOs()) {
    ut::Context context(name);
    const util::Bytes original = harness::readMachO(name);
    const uint64_t size = harness::machoNumber(name, "size");
    const uint64_t commandsEnd = harness::machoNumber(name, "commands_end");
    const uint64_t linkeditOffset =
        harness::machoNumber(name, "linkedit_offset");

    const bool be = harness::machoNumber(name, "bigendian") == 1;
    util::Bytes data = original;
    uint32_t offset = 0;
    std::string error;
    REQUIRE(macho::reserveSignature(data, 1000, offset, error));
    CHECK_EQ(offset, util::alignUp(size, 16));
    CHECK_EQ(data.size(), offset + 1000u);

    // The new load command follows the others.
    CHECK_EQ(macho::read32(data.data() + commandsEnd, be),
             macho::LCCodeSignature);
    CHECK_EQ(macho::read32(data.data() + commandsEnd + 4, be), 16u);
    CHECK_EQ(macho::read32(data.data() + commandsEnd + 8, be), offset);
    CHECK_EQ(macho::read32(data.data() + commandsEnd + 12, be), 1000u);
    CHECK_EQ(macho::read32(data.data() + 16, be),
             harness::machoNumber(name, "ncmds") + 1);

    macho::Image image;
    REQUIRE(macho::parseImage(data, image, error));
    CHECK(image.hasSignature);
    CHECK_EQ(image.signatureOffset, offset);
    const macho::Segment *linkedit = image.findSegment("__LINKEDIT");
    REQUIRE(linkedit != nullptr);
    CHECK_EQ(linkedit->fileSize, offset + 1000u - linkeditOffset);
    // 16 KiB, as with Apple's codesign, also for 4 KiB pages.
    CHECK_EQ(linkedit->vmSize, util::alignUp(linkedit->fileSize, 0x4000));

    // A second reservation keeps the place of the first one.
    REQUIRE(macho::reserveSignature(data, 3000, offset, error));
    CHECK_EQ(offset, util::alignUp(size, 16));
    CHECK_EQ(data.size(), offset + 3000u);
    CHECK_EQ(macho::read32(data.data() + 16, be),
             harness::machoNumber(name, "ncmds") + 1);

    // The padding before the signature stays in __LINKEDIT, so the file is
    // the one before if its size was a multiple of 16.
    REQUIRE(macho::removeSignature(data, error));
    REQUIRE(macho::parseImage(data, image, error));
    linkedit = image.findSegment("__LINKEDIT");
    REQUIRE(linkedit != nullptr);
    CHECK_EQ(data.size(), util::alignUp(size, 16));
    CHECK_EQ(linkedit->fileSize, data.size() - linkeditOffset);

    // The size in memory stays the one of the signed file, as with Apple's
    // codesign.
    CHECK_EQ(linkedit->vmSize,
             util::alignUp(offset + 3000u - linkeditOffset, 0x4000));
    macho::Image before;
    REQUIRE(macho::parseImage(original, before, error));
    data = withLinkeditVMSize(data, before.findSegment("__LINKEDIT")->vmSize);

    if (size % 16 == 0)
      CHECK(data == original);
    else
      CHECK(std::equal(original.begin() + linkeditOffset, original.end(),
                       data.begin() + linkeditOffset));
  }
}

// The bytes that a PowerPC file must have after the edits, written down
// from <mach-o/loader.h> and not computed with the code under test.
TEST("a big-endian file is edited in its byte order") {
  for (const char *name : {"ppc-exe", "ppc64-exe"}) {
    ut::Context context(name);
    const util::Bytes original = harness::readMachO(name);
    const uint64_t commandsEnd = harness::machoNumber(name, "commands_end");
    const uint64_t ncmds = harness::machoNumber(name, "ncmds");
    const bool is64 = harness::machoNumber(name, "is64") == 1;
    const uint64_t linkeditOffset =
        harness::machoNumber(name, "linkedit_offset");
    const uint64_t offset = util::alignUp(original.size(), 16);
    util::Bytes data = original;
    uint32_t signatureOffset = 0;
    std::string error;
    REQUIRE(macho::reserveSignature(data, 0x1234, signatureOffset, error));
    REQUIRE(signatureOffset == offset);

    // LC_CODE_SIGNATURE: cmd 0x1d, cmdsize 16, dataoff, datasize.
    const uint8_t expected[16] = {
        0,    0,    0,    0x1d, 0,    0,    0, 16,
        uint8_t(offset >> 24), uint8_t(offset >> 16), uint8_t(offset >> 8),
        uint8_t(offset), 0, 0, 0x12, 0x34};
    CHECK(std::equal(expected, expected + 16, data.begin() + commandsEnd));

    // ncmds and sizeofcmds, at 16 and 20.
    const uint32_t newCommands = static_cast<uint32_t>(ncmds + 1);
    CHECK(data[16] == 0 && data[17] == 0 && data[18] == 0 &&
          data[19] == newCommands);
    const uint32_t newSize =
        static_cast<uint32_t>(commandsEnd - (is64 ? 32 : 28) + 16);
    CHECK(data[20] == 0 && data[21] == 0 && data[22] == (newSize >> 8) &&
          data[23] == (newSize & 0xff));

    // The size of __LINKEDIT in the file and in memory, in big-endian.
    macho::Image image;
    REQUIRE(macho::parseImage(data, image, error));
    const macho::Segment *linkedit = image.findSegment("__LINKEDIT");
    REQUIRE(linkedit != nullptr);
    const uint8_t *p = data.data() + linkedit->commandOffset;
    const uint64_t fileSize = offset + 0x1234 - linkeditOffset;
    const uint64_t vmSize = util::alignUp(fileSize, 0x4000);

    if (is64) {
      CHECK_EQ(util::readBE64(p + 32), vmSize);
      CHECK_EQ(util::readBE64(p + 48), fileSize);
    } else {
      CHECK_EQ(util::readBE32(p + 28), vmSize);
      CHECK_EQ(util::readBE32(p + 36), fileSize);
    }

    // Everything before the signature and the new command is as it was.
    CHECK(std::equal(original.begin() + commandsEnd + 16,
                     original.begin() + linkeditOffset,
                     data.begin() + commandsEnd + 16));
    CHECK(std::equal(original.begin() + linkeditOffset, original.end(),
                     data.begin() + linkeditOffset));

    // Replacing keeps the position and writes the new size only.
    uint32_t again = 0;
    REQUIRE(macho::reserveSignature(data, 0x2000, again, error));
    CHECK_EQ(again, signatureOffset);
    CHECK(data[commandsEnd + 14] == 0x20 && data[commandsEnd + 15] == 0);
    CHECK(data[16 + 3] == newCommands);

    // Removing restores the original bytes, but for the padding.
    REQUIRE(macho::removeSignature(data, error));
    CHECK_EQ(data.size(), offset);
    CHECK(data[19] == ncmds);
    CHECK(std::equal(original.begin() + linkeditOffset, original.end(),
                     data.begin() + linkeditOffset));
    CHECK(std::all_of(data.begin() + commandsEnd,
                      data.begin() + commandsEnd + 16,
                      [](uint8_t byte) { return byte == 0; }));
  }
}

TEST("a new reservation keeps the bytes of the old signature") {
  // Apple's codesign leaves what the new signature does not overwrite.
  util::Bytes data = harness::readMachO("x86_64-exe");
  uint32_t offset = 0;
  std::string error;
  REQUIRE(macho::reserveSignature(data, 1000, offset, error));
  std::fill(data.begin() + offset, data.end(), 0xaa);

  REQUIRE(macho::reserveSignature(data, 500, offset, error));
  REQUIRE(data.size() == offset + 500u);
  CHECK(std::all_of(data.begin() + offset, data.end(),
                    [](uint8_t byte) { return byte == 0xaa; }));

  REQUIRE(macho::reserveSignature(data, 800, offset, error));
  REQUIRE(data.size() == offset + 800u);
  CHECK(std::all_of(data.begin() + offset, data.begin() + offset + 500,
                    [](uint8_t byte) { return byte == 0xaa; }));
  CHECK(std::all_of(data.begin() + offset + 500, data.end(),
                    [](uint8_t byte) { return byte == 0; }));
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

TEST("getSignatureOffset matches reserveSignature and keeps the slice") {
  for (const std::string &name : harness::signableMachOs()) {
    ut::Context context(name);
    const util::Bytes original = harness::readMachO(name);
    macho::Image image;
    std::string error;
    REQUIRE(macho::parseImage(original, image, error));

    uint32_t probed = 0, reserved = 0;
    const bool probe =
        macho::getSignatureOffset(original, image, probed, error);
    util::Bytes data = original;
    CHECK_EQ(macho::reserveSignature(data, 64, reserved, error), probe);

    if (probe)
      CHECK_EQ(probed, reserved);
  }

  // A signed file keeps its offset.
  util::Bytes data = harness::readMachO("arm64-exe");
  uint32_t offset = 0, again = 0;
  std::string error;
  REQUIRE(macho::reserveSignature(data, 500, offset, error));
  macho::Image image;
  REQUIRE(macho::parseImage(data, image, error));
  REQUIRE(macho::getSignatureOffset(data, image, again, error));
  CHECK_EQ(again, offset);

  data = harness::readMachO("arm64-noroom");
  REQUIRE(macho::parseImage(data, image, error));
  CHECK(!macho::getSignatureOffset(data, image, offset, error));
  CHECK_CONTAINS(error, "there is no room for LC_CODE_SIGNATURE");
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

  // The same with 32-bit PowerPC files: 12 and 16 bytes of room.
  data = harness::readMachO("ppc-noroom");
  CHECK(!macho::reserveSignature(data, 100, offset, error));
  CHECK_CONTAINS(error, "there is no room for LC_CODE_SIGNATURE");
  CHECK(data == harness::readMachO("ppc-noroom"));

  data = harness::readMachO("ppc-exactroom");
  CHECK(macho::reserveSignature(data, 100, offset, error));

  data = harness::readMachO("arm64-trailing");
  CHECK(!macho::reserveSignature(data, 100, offset, error));
  CHECK_EQ(error, "__LINKEDIT does not end at the end of the file");

  data = harness::readMachO("arm64-exe");
  CHECK(!macho::removeSignature(data, error));
  CHECK_EQ(error, "the file has no code signature");
}

TEST("damaged big-endian files are errors and stay unchanged") {
  const util::Bytes good = harness::readMachO("ppc-exe");
  uint32_t offset = 0;
  std::string error;

  // __LINKEDIT is not at the end of the file.
  util::Bytes data = good;
  data.push_back(0);
  util::Bytes before = data;
  CHECK(!macho::reserveSignature(data, 100, offset, error));
  CHECK_EQ(error, "__LINKEDIT does not end at the end of the file");
  CHECK(data == before);

  // sizeofcmds as a little-endian writer would store it.
  data = good;
  util::writeLE32(data.data() + 20, util::readBE32(good.data() + 20));
  before = data;
  CHECK(!macho::reserveSignature(data, 100, offset, error));
  CHECK(data == before);
  CHECK(!macho::removeSignature(data, error));
  CHECK(data == before);

  // A signed file whose signature range ends before the end of the file.
  data = good;
  REQUIRE(macho::reserveSignature(data, 64, offset, error));
  const uint64_t commandsEnd = harness::machoNumber("ppc-exe", "commands_end");
  util::writeBE32(data.data() + commandsEnd + 12, 32);
  before = data;
  CHECK(!macho::removeSignature(data, error));
  CHECK_EQ(error, "the code signature is not at the end of the file");
  CHECK(!macho::reserveSignature(data, 64, offset, error));
  CHECK(data == before);

  // A signature range outside of the file.
  util::writeBE32(data.data() + commandsEnd + 12, 0x7ffffff0);
  before = data;
  CHECK(!macho::removeSignature(data, error));
  CHECK_EQ(error, "the code signature is outside of the file");
  CHECK(data == before);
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

TEST("a signature that would start above 4 GiB is refused") {
  uint32_t offset = 0;
  std::string error;
  REQUIRE(macho::getAppendedOffset(0xffffffefULL, offset, error));
  CHECK_EQ(offset, 0xfffffff0u);

  // The offset must not wrap around.
  for (uint64_t size : {0xfffffff1ULL, 4400000000ULL}) {
    error.clear();
    CHECK(!macho::getAppendedOffset(size, offset, error));
    CHECK_EQ(error, "the file is too large for a code signature");
  }
}
