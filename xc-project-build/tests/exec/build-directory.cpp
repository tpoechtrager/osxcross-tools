/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


// The mark of the build directories (src/exec/build-directory.h). What Xcode
// does with its own mark was measured with Xcode 27.3.

#include <cerrno>
#include <csignal>
#include <string>
#include <vector>

#include <sys/resource.h>
#include <unistd.h>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "exec/build-directory.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace {

void copy(const std::string &from, const std::string &to) {
  REQUIRE(util::copyTree(from, to, std::vector<std::string>()));
}

} // unnamed namespace

TEST("a directory is marked if the build creates it") {
  const std::string dir = ut::tmpDir() + "/a/b";
  std::string error;
  CHECK(!exec::isMarkedBuildDirectory(dir));
  REQUIRE(exec::makeBuildDirectory(dir, error));
  CHECK(exec::isMarkedBuildDirectory(dir));
  CHECK(exec::isMarkedBuildDirectory(dir + "/"));
  CHECK(!exec::isMarkedBuildDirectory(ut::tmpDir() + "/a"));

  // A directory in a marked one needs its own mark.
  REQUIRE(ut::makeDirs(dir + "/c"));
  REQUIRE(exec::makeBuildDirectory(dir + "/c", error));
  CHECK(!exec::isMarkedBuildDirectory(dir + "/c"));
}

TEST("a directory that exists is not marked") {
  const std::string dir = ut::tmpDir() + "/empty";
  std::string error;
  REQUIRE(ut::makeDirs(dir));
  REQUIRE(exec::makeBuildDirectory(dir, error));
  CHECK(!exec::isMarkedBuildDirectory(dir));
  std::vector<std::string> names;
  REQUIRE(util::listDirectory(dir, names));
  CHECK(names.empty());
}

TEST("a build directory that cannot be created") {
  const std::string file = ut::tmpDir() + "/file";
  std::string error;
  REQUIRE(ut::writeFile(file, ""));
  CHECK(!exec::makeBuildDirectory(file + "/build", error));
  CHECK_CONTAINS(error, "unable to create '" + file + "/build': ");
}

// A file size limit of 0 lets the directory be made, but not the mark in it.
TEST("a build directory without its mark does not stay") {
  const std::string dir = ut::tmpDir() + "/a/build";
  const std::string old = ut::tmpDir() + "/old";
  std::string error;
  std::string oldError;
  REQUIRE(ut::makeDirs(old));
  struct rlimit limit;
  REQUIRE(getrlimit(RLIMIT_FSIZE, &limit) == 0);
  const struct rlimit none = {0, limit.rlim_max};
  const auto handler = std::signal(SIGXFSZ, SIG_IGN);
  REQUIRE(setrlimit(RLIMIT_FSIZE, &none) == 0);
  const bool made = exec::makeBuildDirectory(dir, error);
  const bool kept = exec::makeBuildDirectory(old, oldError);
  setrlimit(RLIMIT_FSIZE, &limit);
  std::signal(SIGXFSZ, handler);
  CHECK(!made);
  CHECK_CONTAINS(error, "unable to create '" + dir + "': ");
  CHECK(!util::pathExists(dir));
  CHECK(kept);
  CHECK(util::isDirectory(old));
}

TEST("the mark does not count in a copy of the directory") {
  const std::string dir = ut::tmpDir() + "/build";
  const std::string other = ut::tmpDir() + "/other";
  const std::string renamed = ut::tmpDir() + "/renamed";
  std::string error;
  REQUIRE(exec::makeBuildDirectory(dir, error));
  copy(dir, other);
  CHECK(!exec::isMarkedBuildDirectory(other));

  REQUIRE(platform::renameFile(dir, renamed));
  CHECK(exec::isMarkedBuildDirectory(renamed));

  // The copy goes to the place of the first directory, as a backup would.
  REQUIRE(platform::renameFile(other, dir));
  CHECK(exec::isMarkedBuildDirectory(dir));
}

TEST("a link to a marked directory is not marked") {
  const std::string dir = ut::tmpDir() + "/build";
  const std::string link = ut::tmpDir() + "/link";
  std::string error;
  REQUIRE(exec::makeBuildDirectory(dir, error));
  REQUIRE(ut::makeSymlink(dir, link));
  CHECK(!exec::isMarkedBuildDirectory(link));
  CHECK(!exec::isMarkedBuildDirectory(link + "/"));
}

TEST("other files with the name of the mark") {
  const std::string dir = ut::tmpDir() + "/dir";
  const std::string mark = dir + "/.xc-project-build-directory";
  const std::string text =
      "Created by xc-project-build, which deletes this directory with "
      "clean.\n";
  REQUIRE(ut::makeDirs(dir));

  for (const std::string &content :
       {std::string(), std::string("\n"), text, text + "\n", text + "1 1",
        text + "1 1\n", text + "1 1\n/\n", "1 1\n" + dir + "\n"}) {
    ut::Context context(content);
    REQUIRE(ut::writeFile(mark, content));
    CHECK(!exec::isMarkedBuildDirectory(dir));
  }
}

TEST("the mark of Xcode counts on macOS") {
  if (!platform::isMacOS())
    SKIP("only on macOS");

  const std::string dir = ut::tmpDir() + "/dir";
  REQUIRE(ut::makeDirs(dir));

  for (const std::string value : {"false", "true"}) {
    const ut::RunResult result = ut::runProcess(
        {"/usr/bin/xattr", "-w", "com.apple.xcode.CreatedByBuildSystem", value,
         dir},
        {"PATH=/usr/bin:/bin"});
    REQUIRE(result.exitCode == 0);
    CHECK_EQ(exec::isMarkedBuildDirectory(dir), value == "true");
  }
}

TEST("a removal that fails keeps the marks") {
  if (geteuid() == 0)
    SKIP("root may remove everything");

  // The name of the mark sorts before the others.
  const std::string dir = ut::tmpDir() + "/out/build";
  std::string error;
  REQUIRE(exec::makeBuildDirectory(dir, error));
  REQUIRE(exec::makeBuildDirectory(dir + "/nested", error));
  REQUIRE(ut::writeFile(dir + "/nested/stuck/file", ""));
  REQUIRE(util::setMode(dir + "/nested/stuck", 0555));
  CHECK(!exec::removeBuildTree(dir));
  CHECK(exec::isMarkedBuildDirectory(dir));
  CHECK(exec::isMarkedBuildDirectory(dir + "/nested"));
  REQUIRE(util::setMode(dir + "/nested/stuck", 0755));

  // The directory itself cannot go.
  REQUIRE(util::setMode(ut::tmpDir() + "/out", 0555));
  CHECK(!exec::removeBuildTree(dir));
  CHECK_EQ(errno, EACCES);
  CHECK(exec::isMarkedBuildDirectory(dir));
  CHECK(!util::pathExists(dir + "/nested"));
  REQUIRE(util::setMode(ut::tmpDir() + "/out", 0755));

  CHECK(exec::removeBuildTree(dir));
  CHECK(!util::pathExists(dir));
  CHECK(exec::removeBuildTree(dir));
}
