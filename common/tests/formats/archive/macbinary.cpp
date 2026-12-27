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

#include "common/formats/archive/macbinary.h"

#include <cstring>

#include "common/formats/archive/file-source.h"
#include "common/base/util/file.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

// A header written by hand (MacBinary III, file name "A", type and creator
// 0). The CRC-16 values come from Python's binascii.crc_hqx(header[:124], 0).
Bytes header(uint32_t dataLength, uint32_t resourceLength, uint8_t version,
             uint16_t crc) {
  Bytes h(128, 0);
  h[1] = 1;
  h[2] = 'A';
  h[83] = static_cast<uint8_t>(dataLength >> 24);
  h[84] = static_cast<uint8_t>(dataLength >> 16);
  h[85] = static_cast<uint8_t>(dataLength >> 8);
  h[86] = static_cast<uint8_t>(dataLength);
  h[87] = static_cast<uint8_t>(resourceLength >> 24);
  h[88] = static_cast<uint8_t>(resourceLength >> 16);
  h[89] = static_cast<uint8_t>(resourceLength >> 8);
  h[90] = static_cast<uint8_t>(resourceLength);
  memcpy(&h[102], "mBIN", 4);
  h[122] = version;
  h[123] = 129;
  h[124] = static_cast<uint8_t>(crc >> 8);
  h[125] = static_cast<uint8_t>(crc);
  return h;
}

bool find(const Bytes &bytes, uint64_t &offset, uint64_t &length) {
  archive::MemorySource source(bytes);
  return archive::findMacBinaryDataFork(source, offset, length);
}

} // unnamed namespace

TEST("a MacBinary III header gives the data fork") {
  Bytes file = header(1000, 0, 130, 0xb378);
  file.resize(128 + 1024);
  uint64_t offset = 0, length = 0;
  REQUIRE(find(file, offset, length));
  CHECK_EQ(offset, 128u);
  CHECK_EQ(length, 1000u);
}

TEST("a MacBinary II header and an empty or cut-off resource fork work") {
  Bytes file = header(300, 5000, 129, 0x3b70);
  file.resize(128 + 300);
  uint64_t offset = 0, length = 0;
  REQUIRE(find(file, offset, length));
  CHECK_EQ(length, 300u);

  file = header(0, 0, 130, 0x5e8b);
  REQUIRE(find(file, offset, length));
  CHECK_EQ(length, 0u);
}

TEST("a header with a wrong CRC, version or layout is not MacBinary") {
  uint64_t offset = 0, length = 0;
  Bytes good = header(100, 0, 130, 0x3de3);
  good.resize(256);
  REQUIRE(find(good, offset, length));

  Bytes file = good;
  file[125] ^= 1;
  CHECK(!find(file, offset, length));

  // Each of these has a CRC that matches its bytes, so only the rule fails.
  CHECK(!find(header(100, 0, 131, 0x0ed2), offset, length));
  Bytes noName = header(100, 0, 130, 0x1044);
  noName.resize(256);
  noName[1] = 0;
  CHECK(!find(noName, offset, length));
}

TEST("the data fork follows a secondary header") {
  uint64_t offset = 0, length = 0;
  Bytes file = header(100, 0, 130, 0xb2b5);
  file[121] = 200; // padded to 256 bytes
  file.resize(128 + 256 + 100);
  REQUIRE(find(file, offset, length));
  CHECK_EQ(offset, 384u);
  CHECK_EQ(length, 100u);

  // The data fork, or already the secondary header, is cut off.
  file.pop_back();
  CHECK(!find(file, offset, length));
  Bytes longer = header(100, 0, 130, 0xb923);
  longer[120] = 0xff;
  longer[121] = 0xff;
  longer.resize(4096);
  CHECK(!find(longer, offset, length));
}

// The CRC-16 0xe820 is binascii.crc_hqx(header[:124], 0) of the bytes below.
TEST("readMacBinaryHeader gives the fields of the header") {
  Bytes file(128 + 1000, 0);
  file[1] = 8;
  memcpy(&file[2], "Disk.dmg", 8);
  memcpy(&file[65], "dmg ", 4);
  memcpy(&file[69], "ddsk", 4);
  file[73] = 0x01;
  file[101] = 0x20;
  file[85] = 0x03; // data fork: 1000
  file[86] = 0xe8;
  file[90] = 33;   // resource fork
  const uint8_t created[] = {0xb2, 0xd0, 0x5e, 0x00}; // 3000000000
  const uint8_t modified[] = {0xb2, 0xd0, 0x5e, 0x64}; // 3000000100
  memcpy(&file[91], created, 4);
  memcpy(&file[95], modified, 4);
  memcpy(&file[102], "mBIN", 4);
  file[122] = 130;
  file[123] = 129;
  file[124] = 0xe8;
  file[125] = 0x20;
  archive::MemorySource source(file);
  archive::MacBinaryHeader header;
  REQUIRE(archive::readMacBinaryHeader(source, header));
  CHECK_EQ(header.name, std::string("Disk.dmg"));
  CHECK_EQ(header.type, std::string("dmg "));
  CHECK_EQ(header.creator, std::string("ddsk"));
  CHECK_EQ(header.finderFlags, 0x0120);
  CHECK_EQ(header.dataLength, 1000u);
  CHECK_EQ(header.resourceLength, 33u);
  CHECK_EQ(header.created, 3000000000u);
  CHECK_EQ(header.modified, 3000000100u);
  CHECK_EQ(header.version, 130);
  CHECK(header.hasSignature);
  // 1904-01-01 plus 3000000000 s is 1999-01-24 05:20:00 (Python's datetime),
  // which is 917155200 in Unix time.
  CHECK_EQ(static_cast<int64_t>(header.created) -
               archive::MacBinaryEpochOffset,
           917155200);

  // The fields are read from a header whose forks do not fit the file.
  file.resize(200);
  archive::MemorySource cut(file);
  CHECK(archive::readMacBinaryHeader(cut, header));
  uint64_t offset = 0, length = 0;
  CHECK(!archive::findMacBinaryDataFork(cut, offset, length));

  // MacBinary II has version 129 and no "mBIN"; the CRC is again from
  // Python's crc_hqx.
  file.resize(128 + 1000);
  memset(&file[102], 0, 4);
  file[122] = 129;
  file[124] = 0xb6;
  file[125] = 0x28;
  archive::MemorySource second(file);
  REQUIRE(archive::readMacBinaryHeader(second, header));
  CHECK_EQ(header.version, 129);
  CHECK(!header.hasSignature);

  // A byte that changed after the CRC was made.
  file[2] = 'X';
  archive::MemorySource damaged(file);
  CHECK(!archive::readMacBinaryHeader(damaged, header));
}

TEST("a data fork that is longer than the file is refused") {
  Bytes file = header(1000, 0, 130, 0xb378);
  file.resize(128 + 999);
  uint64_t offset = 0, length = 0;
  CHECK(!find(file, offset, length));
  CHECK(!find(Bytes(100, 0), offset, length));
  CHECK(!find(Bytes(), offset, length));
}

TEST("a file source with a window reads the data fork") {
  Bytes bytes(1000);

  for (size_t i = 0; i < bytes.size(); i++)
    bytes[i] = static_cast<uint8_t>(i * 3);

  const std::string path = ut::tmpDir() + "/window.bin";
  REQUIRE(util::writeFile(path, bytes));
  archive::FileSource source;
  std::string error;
  REQUIRE(source.open(path, error));
  CHECK(!source.setWindow(900, 101, error));
  CHECK_CONTAINS(error, "not inside");
  CHECK(!source.setWindow(1001, 0, error));
  REQUIRE(source.setWindow(128, 500, error));
  CHECK_EQ(source.size(), 500u);

  uint8_t buffer[10];
  REQUIRE(source.read(0, buffer, 10, error));
  CHECK_EQ(buffer[0], static_cast<uint8_t>(128 * 3));
  REQUIRE(source.read(490, buffer, 10, error));
  CHECK_EQ(buffer[9], static_cast<uint8_t>(627 * 3));
  CHECK(!source.read(491, buffer, 10, error));
  CHECK_CONTAINS(error, "beyond");
}

TEST("opening another file drops the window of the first one") {
  const std::string first = ut::tmpDir() + "/first.bin";
  const std::string second = ut::tmpDir() + "/second.bin";
  REQUIRE(util::writeFile(first, Bytes(1000, 'a')));
  REQUIRE(util::writeFile(second, Bytes(300, 'b')));
  archive::FileSource source;
  std::string error;
  REQUIRE(source.open(first, error));
  REQUIRE(source.setWindow(128, 500, error));
  CHECK_EQ(source.size(), 500u);

  // A failed open closes the first file and drops the window as well.
  CHECK(!source.open(ut::tmpDir() + "/missing.bin", error));
  CHECK(source.size() != 500u);

  REQUIRE(source.open(second, error));
  CHECK_EQ(source.size(), 300u);
  uint8_t buffer[10];
  REQUIRE(source.read(0, buffer, 10, error));
  CHECK_EQ(buffer[0], 'b');
  REQUIRE(source.read(290, buffer, 10, error));
}
