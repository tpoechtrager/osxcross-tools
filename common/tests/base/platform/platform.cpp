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

// The POSIX implementation of base/platform/platform.h.

#include <cerrno>
#include <string>
#if !defined(_WIN32)
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("POSIX paths are not changed") {
  CHECK_EQ(platform::normalizePath("a\\b/c"), "a\\b/c");
  CHECK(platform::isAbsolutePath("/x"));
  CHECK(!platform::isAbsolutePath("x/y"));
  CHECK(!platform::isAbsolutePath("C:/x"));
  CHECK_EQ(platform::getRootLength("/x"), 1u);
  CHECK_EQ(platform::getRootLength("x"), 0u);
}

TEST("an absolute path from the current directory, without . and ..") {
  // getcwd() and realpath() both give the directory without links.
  const std::string current = platform::getRealPath(".");
  CHECK_EQ(platform::getAbsolutePath("."), current);
  CHECK_EQ(platform::getAbsolutePath("a/./b/../c/"), current + "/a/c");
  CHECK_EQ(platform::getAbsolutePath("/x/../../y//z/."), "/y/z");
  CHECK_EQ(platform::getAbsolutePath("/.."), "/");
}

TEST("the base name and directory name with a root") {
  CHECK_EQ(util::getBaseName("/"), "");
  CHECK_EQ(util::getDirName("/"), "/");
  CHECK_EQ(util::getBaseName("//"), "");
  CHECK_EQ(util::getDirName("//a"), "/");
  CHECK_EQ(util::getBaseName("/a/b//"), "b");
  CHECK_EQ(util::getDirName("/a/b//"), "/a");
  CHECK_EQ(util::getDirName("/a"), "/");
  CHECK_EQ(util::getDirName("a"), ".");
  CHECK_EQ(util::getBaseName("a/b"), "b");
  CHECK_EQ(util::getDirName("a/b"), "a");
}

TEST("appending creates a file and keeps earlier writes") {
  const std::string path = ut::tmpDir() + "/list";
  REQUIRE(platform::writeFile(path, {'a'}, true));
  REQUIRE(platform::writeFile(path, {'b'}, true));
  std::string data;
  REQUIRE(ut::readFile(path, data));
  CHECK_EQ(data, "ab");
  REQUIRE(platform::writeFile(path, {'c'}));
  REQUIRE(ut::readFile(path, data));
  CHECK_EQ(data, "c");
}

TEST("renameFile moves a file and keeps its contents") {
  const std::string path = ut::tmpDir() + "/original";
  const std::string backup = ut::tmpDir() + "/backup";
  REQUIRE(ut::writeFile(path, "old"));
  REQUIRE(platform::renameFile(path, backup));
  CHECK(!ut::pathExists(path));
  std::string data;
  REQUIRE(ut::readFile(backup, data));
  CHECK_EQ(data, "old");
}

TEST("renameFileOver replaces an existing file in one step") {
  const std::string from = ut::tmpDir() + "/new-file";
  const std::string to = ut::tmpDir() + "/old-file";
  REQUIRE(ut::writeFile(from, "new"));
  REQUIRE(ut::writeFile(to, "old"));
  REQUIRE(platform::renameFileOver(from, to));
  CHECK(!ut::pathExists(from));
  std::string data;
  REQUIRE(ut::readFile(to, data));
  CHECK_EQ(data, "new");

  // Without an existing file it is a plain rename.
  REQUIRE(ut::writeFile(from, "again"));
  REQUIRE(platform::renameFileOver(from, ut::tmpDir() + "/fresh-file"));
  REQUIRE(ut::readFile(ut::tmpDir() + "/fresh-file", data));
  CHECK_EQ(data, "again");

  // A missing source changes nothing.
  CHECK(!platform::renameFileOver(ut::tmpDir() + "/missing-file", to));
  REQUIRE(ut::readFile(to, data));
  CHECK_EQ(data, "new");
}

TEST("readFile reads files around the size of its chunks") {
  const size_t sizes[] = {0, 1, 65535, 65536, 65537, 200000};

  for (size_t size : sizes) {
    ut::Context context(std::to_string(size));
    const std::string path = ut::tmpDir() + "/sized";
    std::vector<uint8_t> content(size);

    for (size_t i = 0; i < size; ++i)
      content[i] = static_cast<uint8_t>(i * 7 + i / 251);

    REQUIRE(platform::writeFile(path, content));
    std::vector<uint8_t> data(3, 'x');
    REQUIRE(platform::readFile(path, data));
    CHECK(data == content);
  }

  std::vector<uint8_t> data;
  CHECK(!platform::readFile(ut::tmpDir() + "/missing", data));
}

TEST("ANSI sequences are only for a terminal") {
  // The test program may or may not run in a terminal: a stream that is not
  // one never gets the sequences, and one that is, may.
  for (int stream = 0; stream < 3; ++stream) {
    if (!platform::isTerminal(stream))
      CHECK(!platform::enableAnsiSequences(stream));
  }
}

TEST("the available memory is reported, and is less than the address space") {
  const uint64_t bytes = platform::getAvailableMemory();

#if defined(__linux__) || defined(_WIN32)
  // These systems always tell.
  CHECK(bytes > (16u << 20));
#endif

  // Not more than a terabyte per core is believable; a number that is not
  // even a byte count would be larger.
  CHECK(bytes < (static_cast<uint64_t>(1) << 50));
}

#if !defined(_WIN32)

TEST("the process memory limit is 0 on 64 bit without a resource limit") {
  struct rlimit data;
  REQUIRE(getrlimit(RLIMIT_DATA, &data) == 0);
  bool unlimited = data.rlim_cur == RLIM_INFINITY;
#ifdef RLIMIT_AS
  // OpenBSD has no RLIMIT_AS.
  struct rlimit as;
  REQUIRE(getrlimit(RLIMIT_AS, &as) == 0);
  unlimited = unlimited && as.rlim_cur == RLIM_INFINITY;
#endif
  const uint64_t limit = platform::getProcessMemoryLimit();

  if (sizeof(void *) == 4) {
    CHECK(limit != 0 && limit <= (static_cast<uint64_t>(2) << 30));
  } else if (unlimited) {
    CHECK_EQ(limit, static_cast<uint64_t>(0));
  }
}

TEST("the process memory limit follows RLIMIT_AS and RLIMIT_DATA") {
  const uint64_t size = static_cast<uint64_t>(1) << 30;

  struct Kind {
    int resource;
    const char *name;
  };
  const Kind kinds[] = {
#ifdef RLIMIT_AS
      {RLIMIT_AS, "RLIMIT_AS"},
#endif
      {RLIMIT_DATA, "RLIMIT_DATA"}};

  for (const Kind &kind : kinds) {
    ut::Context context(kind.name);
    const pid_t pid = fork();
    REQUIRE(pid >= 0);

    if (pid == 0) {
      struct rlimit value;
      const int resource = kind.resource;
      value.rlim_cur = value.rlim_max = static_cast<rlim_t>(size);
      // The smaller of the limit and any larger one of the other kind.
      if (setrlimit(resource, &value) != 0) {
#ifdef __APPLE__
        // macOS refuses a limit below the memory that the process has mapped.
        if (errno == EINVAL)
          _exit(0);
#endif
        _exit(2);
      }
      _exit(platform::getProcessMemoryLimit() == size ? 0 : 1);
    }

    int status = 0;
    REQUIRE(waitpid(pid, &status, 0) == pid);
    CHECK(WIFEXITED(status));
    CHECK_EQ(WEXITSTATUS(status), 0);
  }
}

#endif

TEST("a new file belongs to the user") {
  const std::string path = ut::tmpDir() + "/f";
  REQUIRE(ut::writeFile(path, "x"));
  platform::FileInfo info;
  REQUIRE(platform::getFileInfo(path, false, info));
  CHECK_EQ(info.user, static_cast<uint32_t>(geteuid()));
}
