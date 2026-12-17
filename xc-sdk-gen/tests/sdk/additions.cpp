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

#include "sdk/additions.h"

#include "test-framework/test.h"

namespace {

typedef sdk::ToolchainEntry::Type Type;

sdk::ToolchainEntry entry(const std::string &path,
                          Type type = sdk::ToolchainEntry::FILE) {
  sdk::ToolchainEntry e;
  e.path = path;
  e.type = type;
  return e;
}

std::string show(const sdk::Additions &additions) {
  std::string text;

  for (const sdk::Addition &item : additions.items)
    text += item.target + "<-" + item.entry->path + " ";

  text += "|";

  for (const std::string &dir : additions.directories)
    text += " " + dir;

  return text;
}

const sdk::ToolchainEntry::Type Dir = sdk::ToolchainEntry::DIRECTORY;

} // unnamed namespace

TEST("libc++ headers come from usr/include/c++/v1 and replace nothing else") {
  std::vector<sdk::ToolchainEntry> toolchain = {
      entry("usr/include/c++/v1/vector"), entry("usr/include/c++/v1", Dir),
      entry("usr/include/c++/v1/ext", Dir),
      entry("usr/include/c++/v1/ext/hash"), entry("usr/share/man", Dir),
      entry("usr/share/man/man1/ls.1")};
  // The paths are sorted, so that a directory is before its content.
  CHECK_EQ(show(sdk::planAdditions(toolchain, true, false)),
           "usr/include/c++/v1<-usr/include/c++/v1 "
           "usr/include/c++/v1/ext<-usr/include/c++/v1/ext "
           "usr/include/c++/v1/ext/hash<-usr/include/c++/v1/ext/hash "
           "usr/include/c++/v1/vector<-usr/include/c++/v1/vector |"
           " usr/include/c++");
}

TEST("usr/lib/c++/v1 of Xcode 5 is taken first") {
  std::vector<sdk::ToolchainEntry> toolchain = {
      entry("usr/include/c++/v1", Dir), entry("usr/include/c++/v1/vector"),
      entry("usr/lib/c++/v1", Dir), entry("usr/lib/c++/v1/__x5")};
  CHECK_EQ(show(sdk::planAdditions(toolchain, true, false)),
           "usr/include/c++/v1<-usr/lib/c++/v1 "
           "usr/include/c++/v1/__x5<-usr/lib/c++/v1/__x5 |"
           " usr/include/c++");
}

TEST("nothing from libc++ if the SDK has it or the toolchain has none") {
  std::vector<sdk::ToolchainEntry> toolchain = {
      entry("usr/include/c++/v1", Dir), entry("usr/include/c++/v1/vector")};
  CHECK_EQ(show(sdk::planAdditions(toolchain, false, false)),
           "| usr/include/c++");
  // A path that only looks like the directory is not it.
  toolchain = {entry("usr/include/c++/v1x/vector")};
  CHECK_EQ(show(sdk::planAdditions(toolchain, true, false)),
           "| usr/include/c++");
  CHECK_EQ(show(sdk::planAdditions(std::vector<sdk::ToolchainEntry>(), true,
                                   true)),
           "| usr/include/c++");
}

TEST("manual pages go into usr/share/man of the macOS SDK only") {
  std::vector<sdk::ToolchainEntry> toolchain = {
      entry("usr/share/man", Dir), entry("usr/share/man/man1", Dir),
      entry("usr/share/man/man1/ls.1"), entry("usr/share/man/man5", Dir),
      entry("usr/share/mandoc/x")};
  CHECK_EQ(show(sdk::planAdditions(toolchain, false, true)),
           "usr/share/man/man1<-usr/share/man/man1 "
           "usr/share/man/man1/ls.1<-usr/share/man/man1/ls.1 "
           "usr/share/man/man5<-usr/share/man/man5 |"
           " usr/include/c++ usr/share/man");
  CHECK_EQ(show(sdk::planAdditions(toolchain, false, false)),
           "| usr/include/c++");

  // The directory has to exist in the toolchain ("-d $MANDIR").
  toolchain = {entry("usr/share/man/man1/ls.1")};
  CHECK_EQ(show(sdk::planAdditions(toolchain, false, true)),
           "| usr/include/c++");
}

TEST("parentDirectories") {
  std::vector<std::string> parents =
      sdk::parentDirectories("usr/include/c++/v1");
  REQUIRE(parents.size() == 3);
  CHECK_EQ(parents[0], "usr");
  CHECK_EQ(parents[1], "usr/include");
  CHECK_EQ(parents[2], "usr/include/c++");
  CHECK(sdk::parentDirectories("usr").empty());
  CHECK(sdk::parentDirectories("").empty());
}
