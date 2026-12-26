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

#include "common/formats/archive/file-source.h"

#include "common/base/util/file.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("a file source reads ranges and counts the bytes") {
  std::vector<uint8_t> bytes(10000);

  for (size_t i = 0; i < bytes.size(); i++)
    bytes[i] = static_cast<uint8_t>(i * 7);

  const std::string path = ut::tmpDir() + "/data.bin";
  REQUIRE(util::writeFile(path, bytes));

  archive::FileSource source;
  std::string error;
  REQUIRE(source.open(path, error));
  CHECK_EQ(source.size(), 10000u);

  uint8_t buffer[100];
  REQUIRE(source.read(0, buffer, 100, error));
  CHECK_EQ(buffer[1], 7);
  REQUIRE(source.read(9900, buffer, 100, error));
  CHECK_EQ(buffer[99], static_cast<uint8_t>(9999 * 7));
  REQUIRE(source.read(10000, buffer, 0, error));
  CHECK_EQ(source.getBytesRead(), 200u);

  CHECK(!source.read(9901, buffer, 100, error));
  CHECK_CONTAINS(error, "beyond");
  CHECK(!source.read(10001, buffer, 0, error));
  CHECK(!source.read(UINT64_MAX, buffer, 1, error));

  // It works through a SliceSource, as the Content of an .xip does.
  archive::SliceSource slice(source, 500, 1000);
  REQUIRE(slice.read(0, buffer, 4, error));
  CHECK_EQ(buffer[0], static_cast<uint8_t>(500 * 7));
}

TEST("a file source tells which file it reads, also through a link") {
  const std::string path = ut::tmpDir() + "/identity.bin";
  const std::string link = ut::tmpDir() + "/identity.link";
  const std::string other = ut::tmpDir() + "/identity.other";
  REQUIRE(util::writeFile(path, std::vector<uint8_t>(100, 1)));
  REQUIRE(util::writeFile(other, std::vector<uint8_t>(100, 1)));
  ut::removeAll(link);
  REQUIRE(ut::makeSymlink(path, link));
  archive::FileSource source;
  std::string error;
  uint64_t device = 0, file = 0;
  CHECK(!source.getIdentity(device, file));
  REQUIRE(source.open(link, error));
  REQUIRE(source.setWindow(10, 20, error));
  REQUIRE(source.getIdentity(device, file));
  platform::FileInfo info;
  REQUIRE(platform::getFileInfo(path, false, info));
  CHECK_EQ(device, info.device);
  CHECK_EQ(file, info.file);
  REQUIRE(platform::getFileInfo(other, false, info));
  CHECK(file != info.file);
  REQUIRE(platform::getFileInfo(link, false, info));
  CHECK(file != info.file);
}

TEST("a file source fails for a file that is not there") {
  archive::FileSource source;
  std::string error;
  CHECK(!source.open(ut::tmpDir() + "/missing", error));
  CHECK_CONTAINS(error, "missing");
  CHECK_CONTAINS(error, "No such file");
}

TEST("a file source sees that the file became shorter") {
  const std::string path = ut::tmpDir() + "/shrinks.bin";
  REQUIRE(util::writeFile(path, std::vector<uint8_t>(5000, 1)));
  archive::FileSource source;
  std::string error;
  REQUIRE(source.open(path, error));
  REQUIRE(util::writeFile(path, std::vector<uint8_t>(1000, 1)));
  uint8_t buffer[200];
  CHECK(!source.read(4000, buffer, 200, error));
  CHECK_CONTAINS(error, "shorter");
}
