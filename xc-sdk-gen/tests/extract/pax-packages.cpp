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

#include <algorithm>
#include <sstream>

#include "common/base/util/file.h"
#include "harness/tarcheck.h"
#include "harness/tool.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

using harness::filesIn;
using harness::freshDirectory;
using harness::runTool;

std::string image(const std::string &name) {
  return ut::dataDir() + "/oldxcode/" + name + ".in";
}

std::vector<std::string> sdkNames(const std::string &name) {
  std::string text;
  REQUIRE(ut::readFile(ut::dataDir() + "/oldxcode/" + name + ".plan", text));
  std::vector<std::string> names;
  std::istringstream stream(text);
  std::string line;

  while (std::getline(stream, line)) {
    const size_t tab = line.find('\t');

    if (tab != std::string::npos)
      names.push_back(line.substr(tab + 1));
  }

  return names;
}

void checkTarballs(const std::string &name, const std::string &dir) {
  std::vector<std::string> want;

  for (const std::string &sdk : sdkNames(name))
    want.push_back(sdk + ".tar.xz");

  std::sort(want.begin(), want.end());
  CHECK(filesIn(dir) == want);

  for (const std::string &sdk : sdkNames(name)) {
    ut::Context context(name + " " + sdk);
    std::string problems;
    CHECK(harness::checkTar(dir + "/" + sdk + ".tar.xz",
                            ut::dataDir() + "/oldxcode/" + name + "." + sdk +
                                ".expect",
                            problems));
    CHECK_CONTAINS(problems, " 0 problems");
  }
}

} // unnamed namespace

// The images are written by tests/scripts/fixtures/oldxcode.py: the SDK of
// each package is in an archive (a gzip stream of an odc cpio archive) of a
// bundle, as on the DVDs of Xcode 1 and 2. The expectation is that of the
// made-up Xcode of the same tree.
TEST("the SDKs of the bundle packages of Xcode 1 and 2 become tarballs") {
  for (const char *name : {"oldxcode-2", "oldxcode-25"}) {
    ut::Context context(name);
    const std::string dir = freshDirectory(std::string("out-") + name);
    harness::Result result = runTool({"-o", dir, image(name)});
    CHECK_EQ(result.status, 0);
    CHECK_CONTAINS(result.err, "Found 3 SDKs in the disk image, writing all");
    CHECK_CONTAINS(result.err, "Done: 3 tarballs, ");
    checkTarballs(name, dir);
  }
}

TEST("the SDKs of an old Xcode are listed with no libc++ and manual pages") {
  harness::Result result = runTool({"-v", "--list", image("oldxcode-2")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "The disk image has 3 SDKs:");
  CHECK_CONTAINS(result.out, "  MacOSX10.2.8.sdk   -p macos\n");
  CHECK_CONTAINS(result.out, "  MacOSX10.4u.sdk    -p macos\n");
  // The package of a patch and the packages that are not SDKs are left out.
  CHECK_NOT_CONTAINS(result.out, "10.9");
  CHECK_NOT_CONTAINS(result.out, "DevSDK");
  CHECK_CONTAINS(result.out, "size  libc++  man pages\n");
  CHECK_CONTAINS(result.out, "MacOSX  ");
  CHECK_CONTAINS(result.out, "  -       no\n");
}

TEST("the tarballs of an old Xcode do not depend on the number of threads") {
  const std::string base = freshDirectory("oldxcode-j1");
  REQUIRE(runTool({"--reproducible", "-j", "1", "-o", base,
                   image("oldxcode-2")}).status == 0);

  for (const char *jobs : {"2", "8"}) {
    ut::Context context(std::string("-j") + jobs);
    const std::string dir = freshDirectory(std::string("oldxcode-j") + jobs);
    REQUIRE(runTool({"--reproducible", "-j", jobs, "-o", dir,
                     image("oldxcode-2")}).status == 0);
    CHECK(filesIn(dir) == filesIn(base));

    for (const std::string &file : filesIn(base)) {
      std::vector<uint8_t> a, b;
      REQUIRE(util::readFile(base + "/" + file, a));
      REQUIRE(util::readFile(dir + "/" + file, b));
      CHECK(a == b);
    }
  }
}

TEST("a damaged archive in an old Xcode is an error and leaves no files") {
  const std::string dir = freshDirectory("oldxcode-damaged");
  harness::Result result = runTool({"-o", dir, image("oldxcode-damaged")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "MacOSX10.3.9.pkg/Contents/Archive.pax.gz");
  CHECK_CONTAINS(result.err, "checksum");
  CHECK(filesIn(dir).empty());
}

// The hard links of the SDK 10.3.9: odc with the data where the convention
// puts it (with the first link, with the last, with a link outside the SDK
// before or after the links in it, empty files), and newc, which has the
// data with the last link. Each link is a file of its own in the tarball, as
// the expectation of the tree says.
TEST("hard links of an old Xcode are copies, whichever link has the data") {
  for (const char *name : {"oldxcode-links", "oldxcode-links-newc",
                           "oldxcode-newc"}) {
    ut::Context context(name);
    const std::string dir = freshDirectory(std::string("out-") + name);
    harness::Result result = runTool({"-o", dir, image(name)});
    CHECK_EQ(result.status, 0);
    checkTarballs(name, dir);
  }
}

TEST("links without data next to several links with data are an error") {
  const std::string dir = freshDirectory("oldxcode-ambiguous");
  harness::Result result = runTool({"-o", dir, image("oldxcode-ambiguous")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "usr/include/amb-c.h is a hard link without data");
  CHECK(filesIn(dir).empty());
}

TEST("a path in an old Xcode that leaves its SDK is an error, an absolute path "
     "is not part of the SDK") {
  const std::string dir = freshDirectory("oldxcode-dotdot");
  harness::Result result = runTool({"-o", dir, image("oldxcode-dotdot")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "unsafe path in the input: ");
  CHECK_CONTAINS(result.err, "MacOSX10.3.9.sdk/../../outside");
  CHECK(filesIn(dir).empty());

  // The entry is ignored: the tarball is that of the image without it.
  const std::string other = freshDirectory("oldxcode-absolute");
  result = runTool({"-o", other, image("oldxcode-absolute")});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(filesIn(other).size(), 3u);
  std::string problems;
  CHECK(harness::checkTar(other + "/MacOSX10.3.9.sdk.tar.xz",
                          ut::dataDir() +
                              "/oldxcode/oldxcode-2.MacOSX10.3.9.sdk.expect",
                          problems));
  CHECK_CONTAINS(problems, " 0 problems");
}

TEST("a symbolic link with a target of more than 4096 bytes is an error") {
  for (const char *name : {"oldxcode-link-long-alias",
                           "oldxcode-link-long-inner"}) {
    ut::Context context(name);
    const std::string dir = freshDirectory(name);
    harness::Result result = runTool({"-o", dir, image(name)});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "has 5000 bytes, which is too long");
    CHECK(filesIn(dir).empty());
  }
}

TEST("an old Xcode with too many SDK directories or aliases, or a directory "
     "twice, is refused") {
  const struct {
    const char *name;
    const char *message;
  } bad[] = {
      {"oldxcode-dirs-flood", "more SDK directories than this tool handles"},
      {"oldxcode-links-flood", "more SDK aliases than this tool handles"},
      {"oldxcode-dir-twice", "MacOSX10.3.9.sdk is in the archive twice"},
  };

  for (const auto &test : bad) {
    ut::Context context(test.name);
    const std::string dir = freshDirectory(test.name);
    harness::Result result = runTool({"-o", dir, image(test.name)});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, test.message);
    CHECK(filesIn(dir).empty());
  }
}
