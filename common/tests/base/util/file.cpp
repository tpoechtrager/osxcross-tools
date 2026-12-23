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


// Files and paths (base/util/file.h).

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <cerrno>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __linux__
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#endif

#include "common/base/util/file.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

unsigned getMode(const std::string &path) {
  struct stat st;
  return lstat(path.c_str(), &st) ? 0u : st.st_mode & 07777u;
}

#ifdef __linux__
// Lets the kernel return EIO for each attempt of this process to read a
// directory. False if it does not have the filters.
bool failToReadDirectories() {
  struct sock_filter filter[] = {
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
#ifdef SYS_getdents
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_getdents, 1, 0),
#else
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_getdents64, 1, 0),
#endif
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_getdents64, 0, 1),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EIO),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
  };
  struct sock_fprog program;
  program.len = sizeof(filter) / sizeof(filter[0]);
  program.filter = filter;
  return !prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) &&
         !prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program);
}
#endif

} // unnamed namespace

TEST("directories with their parents") {
  const std::string dir = ut::tmpDir() + "/a/b/c";
  CHECK(util::makeDirectories(dir));
  CHECK(util::isDirectory(dir));
  CHECK(util::makeDirectories(dir));
  REQUIRE(ut::writeFile(ut::tmpDir() + "/file", "x"));
  CHECK(!util::makeDirectories(ut::tmpDir() + "/file/d"));
}

TEST("readRegularFile does not read other files") {
  const std::string file = ut::tmpDir() + "/file";
  const std::string link = ut::tmpDir() + "/link";
  const std::string fifo = ut::tmpDir() + "/fifo";
  util::Bytes data;
  REQUIRE(ut::writeFile(file, "content"));
  REQUIRE(ut::makeSymlink("file", link));
  REQUIRE(util::readRegularFile(file, data));
  CHECK_EQ(util::toString(data), "content");
  data.clear();
  REQUIRE(util::readRegularFile(link, data));
  CHECK_EQ(util::toString(data), "content");

  // Without a writer, readFile() would wait for one.
  REQUIRE(mkfifo(fifo.c_str(), 0600) == 0);
  CHECK(!util::readRegularFile(fifo, data));
  CHECK_EQ(errno, ENOTSUP);
  CHECK(!util::readRegularFile("/dev/zero", data));
  CHECK_EQ(errno, ENOTSUP);
  CHECK(!util::readRegularFile(ut::tmpDir(), data));
  CHECK_EQ(errno, EISDIR);
  CHECK(!util::readRegularFile(ut::tmpDir() + "/missing", data));
  CHECK_EQ(errno, ENOENT);
  CHECK_EQ(util::toString(data), "content");
}

#ifdef __linux__
TEST("an error while a directory is read") {
  enum { NOT_REPORTED = 1, WRONG_ERROR, NO_FILTER };
  const std::string dir = ut::tmpDir() + "/dir";
  REQUIRE(ut::writeFile(dir + "/file", "x"));
  const pid_t pid = fork();
  REQUIRE(pid >= 0);

  if (!pid) {
    std::vector<std::string> names;

    if (!failToReadDirectories())
      _exit(NO_FILTER);

    if (util::listDirectory(dir, names))
      _exit(NOT_REPORTED);

    _exit(errno == EIO ? 0 : WRONG_ERROR);
  }

  int status = 0;
  REQUIRE(waitpid(pid, &status, 0) == pid);
  REQUIRE(WIFEXITED(status));

  if (WEXITSTATUS(status) == NO_FILTER)
    SKIP("the kernel does not filter system calls");

  CHECK_EQ(WEXITSTATUS(status), 0);
}
#endif

TEST("a tree is copied with links and modes, without excluded names") {
  const std::string from = ut::tmpDir() + "/My.framework";
  REQUIRE(ut::writeFile(from + "/Versions/A/My", "binary", 0755));
  REQUIRE(ut::writeFile(from + "/Versions/A/Headers/My.h", "header"));
  REQUIRE(ut::writeFile(from + "/Versions/A/lib.tbd", "stub"));
  REQUIRE(symlink("A", (from + "/Versions/Current").c_str()) == 0);
  REQUIRE(symlink("Versions/Current/Headers", (from + "/Headers").c_str()) ==
          0);
  REQUIRE(symlink("Versions/Current/My", (from + "/My").c_str()) == 0);

  const std::string to = ut::tmpDir() + "/copy";
  REQUIRE(util::copyTree(from, to, {"Headers", "*.tbd"}));
  std::string content;
  REQUIRE(ut::readFile(to + "/Versions/A/My", content));
  CHECK_EQ(content, "binary");
  CHECK_EQ(getMode(to + "/Versions/A/My"), 0755u);
  std::string target;
  REQUIRE(util::readLink(to + "/My", target));
  CHECK_EQ(target, "Versions/Current/My");
  REQUIRE(util::readLink(to + "/Versions/Current", target));
  CHECK_EQ(target, "A");
  CHECK(!util::pathExists(to + "/Headers"));
  CHECK(!util::pathExists(to + "/Versions/A/Headers"));
  CHECK(!util::pathExists(to + "/Versions/A/lib.tbd"));

  // The target must not exist.
  CHECK(!util::copyTree(from, to, {}));
}

TEST("a tree is removed, links are not followed") {
  const std::string kept = ut::tmpDir() + "/kept";
  REQUIRE(ut::writeFile(kept + "/file", "x"));
  const std::string dir = ut::tmpDir() + "/tree";
  REQUIRE(ut::writeFile(dir + "/a/b/file", "x"));
  REQUIRE(symlink(kept.c_str(), (dir + "/link").c_str()) == 0);
  CHECK(util::removeTree(dir));
  CHECK(!util::pathExists(dir));
  CHECK(util::pathExists(kept + "/file"));
  CHECK(util::removeTree(dir));
}

TEST("a symbolic link replaces a link or file") {
  const std::string path = ut::tmpDir() + "/Current";
  REQUIRE(ut::writeFile(path, "x"));
  CHECK(util::makeSymlink("A", path));
  CHECK(util::makeSymlink("B", path));
  std::string target;
  REQUIRE(util::readLink(path, target));
  CHECK_EQ(target, "B");
  REQUIRE(util::makeDirectories(ut::tmpDir() + "/dir"));
  CHECK(!util::makeSymlink("A", ut::tmpDir() + "/dir"));
}

TEST("modification times") {
  const std::string path = ut::tmpDir() + "/file";
  REQUIRE(ut::writeFile(path, "x"));
  int64_t before = 0;
  REQUIRE(util::getModificationTime(path, before));
  struct timespec times[2] = {{1000, 0}, {1000, 5}};
  REQUIRE(utimensat(AT_FDCWD, path.c_str(), times, 0) == 0);
  int64_t old = 0;
  REQUIRE(util::getModificationTime(path, old));
  CHECK_EQ(old, int64_t(1000000000005));
  REQUIRE(util::touchFile(path));
  int64_t now = 0;
  REQUIRE(util::getModificationTime(path, now));
  CHECK(now >= before);
  CHECK(!util::getModificationTime(ut::tmpDir() + "/missing", now));
}
