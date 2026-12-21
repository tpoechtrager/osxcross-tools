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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/


#include "extract/pending-files.h"

#include <sstream>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "harness/tool.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

// Makes the temporary file of 'name' with the content 'text'.
std::string makePartial(extract::PendingFiles &outputs,
                        const std::string &name, const std::string &text) {
  platform::FileWriter writer;
  std::string partial, error;
  REQUIRE(outputs.create(
      name, [&writer](const std::string &path) { return writer.create(path); },
      partial, error));
  REQUIRE(writer.write(text.data(), text.size()));
  REQUIRE(writer.close());
  return partial;
}

std::string contentOf(const std::string &path) {
  Bytes data;
  REQUIRE(util::readFile(path, data));
  return std::string(data.begin(), data.end());
}

} // unnamed namespace

TEST("files get their names and the notes are printed only by publish()") {
  const std::string dir = harness::freshDirectory("pending-publish");
  REQUIRE(util::makeDirectories(dir));
  std::ostringstream out;
  extract::Reporter reporter(out, extract::NORMAL, false);
  extract::PendingFiles outputs(dir, false);
  const std::string partial = makePartial(outputs, "a.tar.xz", "abc");
  CHECK_EQ(partial, dir + "/.a.tar.xz.part");
  makePartial(outputs, "b.tar.xz", "def");
  outputs.note(extract::NORMAL, "Wrote a");
  outputs.note(extract::VERBOSE, "hidden");
  outputs.note(extract::NORMAL, "Wrote b");
  CHECK(harness::filesIn(dir) ==
        std::vector<std::string>({".a.tar.xz.part", ".b.tar.xz.part"}));
  CHECK_EQ(out.str(), "");

  std::string error;
  REQUIRE(outputs.publish(&reporter, error));
  CHECK(harness::filesIn(dir) ==
        std::vector<std::string>({"a.tar.xz", "b.tar.xz"}));
  CHECK_EQ(contentOf(dir + "/a.tar.xz"), "abc");
  CHECK_EQ(contentOf(dir + "/b.tar.xz"), "def");
  CHECK_EQ(out.str(), "Wrote a\nWrote b\n");
  CHECK(outputs.paths() ==
        std::vector<std::string>({dir + "/a.tar.xz", dir + "/b.tar.xz"}));
}

TEST("temporary files that are not published are deleted") {
  const std::string dir = harness::freshDirectory("pending-drop");
  REQUIRE(util::makeDirectories(dir));
  std::ostringstream out;
  extract::Reporter reporter(out, extract::NORMAL, false);
  {
    extract::PendingFiles outputs(dir, false);
    makePartial(outputs, "a.tar.xz", "abc");
    outputs.note(extract::NORMAL, "Wrote a");
  }

  CHECK(harness::filesIn(dir).empty());
  CHECK_EQ(out.str(), "");
}

TEST("without force an existing file is kept and nothing is published") {
  const std::string dir = harness::freshDirectory("pending-exists");
  REQUIRE(util::makeDirectories(dir));
  REQUIRE(util::writeFile(dir + "/b.tar.xz", Bytes(3, 'x')));
  std::ostringstream out;
  extract::Reporter reporter(out, extract::NORMAL, false);
  {
    extract::PendingFiles outputs(dir, false);
    makePartial(outputs, "a.tar.xz", "abc");
    makePartial(outputs, "b.tar.xz", "def");
    outputs.note(extract::NORMAL, "Wrote");
    std::string error;
    CHECK(!outputs.publish(&reporter, error));
    CHECK_CONTAINS(error, dir + "/b.tar.xz exists (use -f to overwrite it)");
  }

  // a.tar.xz was new and is deleted again.
  CHECK(harness::filesIn(dir) == std::vector<std::string>({"b.tar.xz"}));
  CHECK(contentOf(dir + "/b.tar.xz") == "xxx");
  CHECK_EQ(out.str(), "");
}

TEST("a failed rename deletes the new files and keeps the replaced ones") {
  // c.tar.xz cannot replace a directory.
  const std::string dir = harness::freshDirectory("pending-rollback");
  REQUIRE(util::makeDirectories(dir + "/c.tar.xz"));
  REQUIRE(util::writeFile(dir + "/b.tar.xz", Bytes(3, 'x')));
  {
    extract::PendingFiles outputs(dir, true);
    makePartial(outputs, "a.tar.xz", "abc");
    makePartial(outputs, "b.tar.xz", "def");
    makePartial(outputs, "c.tar.xz", "ghi");
    std::string error;
    CHECK(!outputs.publish(nullptr, error));
    CHECK_CONTAINS(error, "cannot create " + dir + "/c.tar.xz");
  }

  CHECK(harness::filesIn(dir) ==
        std::vector<std::string>({"b.tar.xz", "c.tar.xz"}));
  CHECK_EQ(contentOf(dir + "/b.tar.xz"), "def");
  CHECK(util::isDirectory(dir + "/c.tar.xz"));
}

#ifndef _WIN32
TEST("temporary names that are taken are skipped and not touched") {
  const std::string dir = harness::freshDirectory("pending-taken");
  REQUIRE(util::makeDirectories(dir));
  const std::string outside = harness::freshDirectory("pending-outside");
  REQUIRE(util::writeFile(outside, Bytes(3, 'o')));
  REQUIRE(util::writeFile(dir + "/.a.tar.xz.part", Bytes(3, 'x')));
  REQUIRE(symlink(outside.c_str(), (dir + "/.a.tar.xz.1.part").c_str()) == 0);
  {
    extract::PendingFiles outputs(dir, false);
    CHECK_EQ(makePartial(outputs, "a.tar.xz", "abc"),
             dir + "/.a.tar.xz.2.part");
  }

  CHECK(harness::filesIn(dir) ==
        std::vector<std::string>({".a.tar.xz.1.part", ".a.tar.xz.part"}));
  CHECK_EQ(contentOf(dir + "/.a.tar.xz.part"), "xxx");
  CHECK_EQ(contentOf(outside), "ooo");
}

TEST("with force a link at the final name is replaced, not followed") {
  const std::string dir = harness::freshDirectory("pending-link");
  REQUIRE(util::makeDirectories(dir));
  const std::string outside = harness::freshDirectory("pending-target");
  REQUIRE(util::writeFile(outside, Bytes(3, 'o')));
  REQUIRE(symlink(outside.c_str(), (dir + "/a.tar.xz").c_str()) == 0);
  extract::PendingFiles outputs(dir, true);
  makePartial(outputs, "a.tar.xz", "abc");
  std::string error;
  REQUIRE(outputs.publish(nullptr, error));
  struct stat info;
  REQUIRE(lstat((dir + "/a.tar.xz").c_str(), &info) == 0);
  CHECK(S_ISREG(info.st_mode));
  CHECK_EQ(contentOf(dir + "/a.tar.xz"), "abc");
  CHECK_EQ(contentOf(outside), "ooo");
}
#endif

TEST("a temporary file that cannot be made is an error") {
  extract::PendingFiles outputs(ut::tmpDir() + "/missing/dir", false);
  platform::FileWriter writer;
  std::string partial, error;
  CHECK(!outputs.create(
      "a.tar.xz",
      [&writer](const std::string &path) { return writer.create(path); },
      partial, error));
  CHECK_CONTAINS(error, "cannot create a temporary file for a.tar.xz");
  CHECK(outputs.paths().empty());
}
