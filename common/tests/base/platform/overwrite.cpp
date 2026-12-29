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

// platform::overwriteFile(). A file size limit (RLIMIT_FSIZE) makes a write
// fail at a chosen step, as a full disk would.

#include <cerrno>
#include <csignal>
#include <string>
#include <vector>

#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace {

std::vector<uint8_t> bytes(const std::string &text) {
  return std::vector<uint8_t>(text.begin(), text.end());
}

std::string content(const std::string &path) {
  std::vector<uint8_t> data;
  CHECK(platform::readFile(path, data));
  return std::string(data.begin(), data.end());
}

ino_t inodeOf(const std::string &path) {
  struct stat info;
  CHECK(!stat(path.c_str(), &info));
  return info.st_ino;
}

void limitFileSize(rlim_t size) {
  signal(SIGXFSZ, SIG_IGN);
  struct rlimit limit = {size, size};
  CHECK(!setrlimit(RLIMIT_FSIZE, &limit));
}

} // unnamed namespace

TEST("overwriteFile keeps inode, mode and hard links") {
  const std::string path = ut::tmpDir() + "/f";
  REQUIRE(ut::writeFile(path, "old content"));
  CHECK(!chmod(path.c_str(), 0640));
  const std::string other = ut::tmpDir() + "/g";
  CHECK(!link(path.c_str(), other.c_str()));
  const std::string symlinked = ut::tmpDir() + "/l";
  CHECK(!symlink("f", symlinked.c_str()));
  const ino_t inode = inodeOf(path);
  std::string error;

  for (const std::string text : {"a much longer new content", "new", ""}) {
    REQUIRE(platform::overwriteFile(symlinked, bytes(text), error));
    CHECK_EQ(content(path), text);
    CHECK_EQ(content(other), text);
    CHECK_EQ(inodeOf(path), inode);
  }

  struct stat info;
  CHECK(!stat(path.c_str(), &info));
  CHECK_EQ(info.st_mode & 07777, 0640u);
  CHECK(!lstat(symlinked.c_str(), &info));
  CHECK(S_ISLNK(info.st_mode));
}

TEST("overwriteFile writes the old content back when a step fails") {
  const std::string path = ut::tmpDir() + "/f";
  const std::string old(100, 'o');

  // Longer: the part behind the old end fails. Shorter and equal: the
  // rewrite fails in the middle. Longer with a limit below the old size.
  const struct {
    size_t size;
    rlim_t limit;
  } cases[] = {{300, 200}, {80, 50}, {100, 50}, {300, 50}};

  for (const auto &item : cases) {
    REQUIRE(ut::writeFile(path, old));
    const ino_t inode = inodeOf(path);
    EXPECT_EXIT(0, "") {
      limitFileSize(item.limit);
      std::string error;
      CHECK(!platform::overwriteFile(path, bytes(std::string(item.size, 'n')),
                                     error));
      CHECK_EQ(errno, EFBIG);
      CHECK_CONTAINS(error, "old content was restored");
      CHECK_EQ(content(path), old);
    };
    CHECK_EQ(content(path), old);
    CHECK_EQ(inodeOf(path), inode);
  }
}

TEST("overwriteFile refuses a file that is missing or cannot be written") {
  std::string error;
  const std::string path = ut::tmpDir() + "/f";
  CHECK(!platform::overwriteFile(path, bytes("x"), error));
  CHECK_EQ(errno, ENOENT);
  REQUIRE(ut::writeFile(path, "old"));

  if (geteuid()) {
    for (int mode : {0400, 0200}) {
      CHECK(!chmod(path.c_str(), mode));
      CHECK(!platform::overwriteFile(path, bytes("x"), error));
      CHECK_EQ(errno, EACCES);
      CHECK(!chmod(path.c_str(), 0600));
      CHECK_EQ(content(path), "old");
    }
  }
}

TEST("overwriteFile writes into what is no regular file") {
  std::string error;
  CHECK(platform::overwriteFile("/dev/null", bytes("x"), error));
}
