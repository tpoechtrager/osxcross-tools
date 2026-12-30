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
 *  exception for OpenSSL; see common/COPYING.                        *
 ***********************************************************************/

#include "common/formats/diskimage/collected-file.h"

#include <sys/time.h>

#include "common/base/platform/tree.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

diskimage::FileState stateOf(const std::string &path) {
  platform::TreeEntry entry;
  REQUIRE(platform::getTreeEntry(path, false, entry));
  diskimage::FileState state;
  state.device = entry.device;
  state.file = entry.file;
  state.size = entry.size;
  state.seconds = entry.modificationTime;
  state.nanoseconds = entry.nanoseconds;
  return state;
}

} // unnamed namespace

TEST("a file of a source is read while it is as collected") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/file", "0123456789"));
  const std::shared_ptr<const std::string> root =
      std::make_shared<const std::string>(dir);
  const diskimage::CollectedFile file(root, "file", stateOf(dir + "/file"));
  uint8_t buffer[4];
  std::string error;
  REQUIRE(file.read(3, buffer, sizeof(buffer), error));
  CHECK_EQ(std::string(buffer, buffer + 4), "3456");

  REQUIRE(ut::writeFile(dir + "/file", "01234567890"));
  CHECK(!file.read(0, buffer, sizeof(buffer), error));
  CHECK_EQ(error, dir + "/file: the file changed while the image was made");

  ut::removeAll(dir + "/file");
  CHECK(!file.read(0, buffer, sizeof(buffer), error));
  CHECK_EQ(error, dir + "/file: No such file or directory");
}

TEST("a file dated after 2262 is read") {
  const std::string path = ut::tmpDir() + "/late";
  REQUIRE(ut::writeFile(path, "late"));
  struct timeval times[2];
  times[0].tv_sec = times[1].tv_sec = static_cast<time_t>(13000000000LL);
  times[0].tv_usec = times[1].tv_usec = 0;

  if (utimes(path.c_str(), times) != 0 || stateOf(path).seconds < 10000000000)
    SKIP("the file system has no such dates");

  const diskimage::CollectedFile file(
      std::make_shared<const std::string>(path), "", stateOf(path));
  uint8_t buffer[4];
  std::string error;
  CHECK(file.read(0, buffer, sizeof(buffer), error));
}
