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


#include <sys/stat.h>

#include <cerrno>

#include <algorithm>

#include "common/base/platform/attributes.h"
#include "common/base/platform/directory.h"
#include "common/base/platform/platform.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("attributes of an entry are written, listed and read") {
  const std::string path = ut::tmpDir() + "/attributes";
  REQUIRE(ut::writeFile(path, "x"));
  const std::vector<uint8_t> value = {'v', 0, 'w'};

  if (!platform::writeEntryAttribute(path, "com.example.b", value))
    SKIP("no extended attributes here");

  // A file that its owner cannot write gets them too, and keeps its mode.
  REQUIRE(chmod(path.c_str(), 0444) == 0);
  CHECK(platform::writeEntryAttribute(path, "com.example.a",
                                      std::vector<uint8_t>()));
  struct stat info;
  REQUIRE(stat(path.c_str(), &info) == 0);
  CHECK_EQ(info.st_mode & 07777, 0444u);

  std::vector<std::string> names;
  REQUIRE(platform::listAttributes(path, names));
  std::vector<std::string> own;

  // macOS may add attributes of its own.
  for (const std::string &name : names) {
    if (name.compare(0, 12, "com.example.") == 0)
      own.push_back(name);
  }

  REQUIRE(own.size() == 2);
  CHECK_EQ(own[0], "com.example.a");
  CHECK_EQ(own[1], "com.example.b");
  std::vector<uint8_t> data;
  REQUIRE(platform::readEntryAttribute(path, "com.example.b", data));
  CHECK(data == value);
  REQUIRE(platform::readEntryAttribute(path, "com.example.b", data, 3));
  CHECK(!platform::readEntryAttribute(path, "com.example.b", data, 2));
  CHECK_EQ(errno, EFBIG);
  REQUIRE(platform::readEntryAttribute(path, "com.example.a", data));
  CHECK(data.empty());
  CHECK(!platform::readEntryAttribute(path, "com.example.c", data));

  // The same through a descriptor, also for a file that its owner cannot
  // write, and for a directory.
  platform::FileReader reader;
  REQUIRE(reader.open(path));
  REQUIRE(platform::readHandleAttribute(reader.handle, "com.example.b", data));
  CHECK(data == value);
  CHECK(platform::writeHandleAttribute(reader.handle, "com.example.c", value));
  REQUIRE(stat(path.c_str(), &info) == 0);
  CHECK_EQ(info.st_mode & 07777, 0444u);
  REQUIRE(platform::listHandleAttributes(reader.handle, names));
  CHECK(std::find(names.begin(), names.end(), "com.example.c") != names.end());
  CHECK(!platform::readHandleAttribute(reader.handle, "com.example.b", data,
                                       2));
  CHECK_EQ(errno, EFBIG);
  platform::Directory directory;
  REQUIRE(directory.openRoot(ut::tmpDir()));
  CHECK(platform::writeHandleAttribute(directory.handle, "com.example.d",
                                       value));
  REQUIRE(platform::readEntryAttribute(ut::tmpDir(), "com.example.d", data));
  CHECK(data == value);

  // A link is not followed.
  const std::string link = ut::tmpDir() + "/attributes-link";
  REQUIRE(ut::makeSymlink("attributes", link));
  CHECK(!platform::readEntryAttribute(link, "com.example.b", data));
}
