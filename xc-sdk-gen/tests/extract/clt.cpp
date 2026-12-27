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

typedef std::vector<uint8_t> Bytes;

std::string input(const std::string &name) {
  return ut::dataDir() + "/clt/" + name + ".in";
}

std::string expectation(const std::string &name, const std::string &sdk) {
  return ut::dataDir() + "/clt/" + name + "." + sdk + ".expect";
}

std::vector<std::string> sdkNames(const std::string &name) {
  std::string text;
  REQUIRE(ut::readFile(ut::dataDir() + "/clt/" + name + ".plan", text));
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

void checkTarballs(const std::string &name, const std::string &dir,
                   const std::string &extension = ".tar.xz") {
  std::vector<std::string> want;

  for (const std::string &sdk : sdkNames(name))
    want.push_back(sdk + extension);

  std::sort(want.begin(), want.end());
  CHECK(filesIn(dir) == want);

  for (const std::string &sdk : sdkNames(name)) {
    ut::Context context(name + " " + sdk);
    std::string problems;
    CHECK(harness::checkTar(dir + "/" + sdk + extension,
                            expectation(name, sdk), problems));
    CHECK_CONTAINS(problems, " 0 problems");
  }
}

bool sameFiles(const std::string &a, const std::string &b) {
  if (filesIn(a) != filesIn(b))
    return false;

  for (const std::string &file : filesIn(a)) {
    Bytes x, y;

    if (!util::readFile(a + "/" + file, x) ||
        !util::readFile(b + "/" + file, y) || x != y)
      return false;
  }

  return true;
}

const char *const Good[] = {"clt-mojave", "clt-two-sdks", "clt-libcxx-in-sdk",
                            "clt-no-executables", "clt-loose"};

} // unnamed namespace

// The images are written by tests/scripts/fixtures/clt.py: a flat package
// with a table that has a directory for each package, SDK packages (with the
// hard links that have their data in every link, aliases that are repeated in
// a second package), and the package of the tools.
TEST("the SDKs of a Command Line Tools image come out as the expectation") {
  for (const char *name : Good) {
    ut::Context context(name);
    const std::string dir = freshDirectory(std::string("clt-") + name);
    harness::Result result = runTool({"-o", dir, input(name)});
    CHECK_EQ(result.status, 0);
    CHECK_CONTAINS(result.err, "Reading ");
    CHECK_CONTAINS(result.err, "Checksums of the packages (SHA-1): ok");
    checkTarballs(name, dir);
  }
}

// Written by fixtures/clt.py as the tools for macOS 10.13 have it: no
// "Command Line Tools.pkg" but a flat package for each part in the root of
// the volume, each with its own table and the checksums in it.
TEST("a Command Line Tools image with a flat package for each part is read") {
  const std::string dir = freshDirectory("clt-loose-v");
  harness::Result result = runTool({"-v", "-o", dir, input("clt-loose")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "3 packages: 3 payloads");
  CHECK_CONTAINS(result.err, "libc++ headers from CLTools_Executables.pkg");
  CHECK_CONTAINS(result.err, "Checksums of the packages (SHA-1): ok");
  checkTarballs("clt-loose", dir);

  result = runTool({"--list", input("clt-loose")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "The Command Line Tools image has 1 SDK:");

  // The wrong SHA-1 in the table of a package is found, as in a flat package
  // of packages.
  const std::string bad = freshDirectory("clt-loose-damaged");
  result = runTool({"-o", bad, input("clt-loose-damaged")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "checksum of CLTools_SDK_0.pkg is wrong");
  CHECK(filesIn(bad).empty());
  result = runTool({"--no-verify", "-o", bad, input("clt-loose-damaged")});
  CHECK_EQ(result.status, 0);
  checkTarballs("clt-loose", bad);
}

TEST("the libc++ headers are read from the tools only for an SDK without") {
  harness::Result result = runTool({"-v", "-o",
                                    freshDirectory("clt-v1"),
                                    input("clt-mojave")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "libc++ headers from CLTools_Executables.pkg");

  // The package of the tools of this image does not decode: it is not read.
  result = runTool({"-v", "-o", freshDirectory("clt-v2"),
                    input("clt-libcxx-in-sdk")});
  CHECK_EQ(result.status, 0);
  CHECK_NOT_CONTAINS(result.err, "libc++ headers from");

  result = runTool({"-v", "-o", freshDirectory("clt-v3"),
                    input("clt-no-executables")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "an SDK has no libc++ headers");
}

TEST("the same bytes with any number of threads and with a full scan") {
  const std::string base = freshDirectory("clt-bytes-1");
  REQUIRE(runTool({"--reproducible", "-j", "1", "-o", base,
                   input("clt-two-sdks")}).status == 0);

  for (const char *jobs : {"2", "3", "8", "16"}) {
    ut::Context context(std::string("-j") + jobs);
    const std::string dir = freshDirectory(std::string("clt-bytes-") + jobs);
    REQUIRE(runTool({"--reproducible", "--full-scan", "-j",
                     jobs, "-o", dir, input("clt-two-sdks")}).status == 0);
    CHECK(sameFiles(base, dir));
  }
}

TEST("--format gz and --list work for a Command Line Tools image") {
  const std::string dir = freshDirectory("clt-gz");
  REQUIRE(runTool({"--format", "gz", "-o", dir,
                   input("clt-two-sdks")}).status == 0);
  checkTarballs("clt-two-sdks", dir, ".tar.gz");

  harness::Result result = runTool({"--list", input("clt-two-sdks")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "The Command Line Tools image has 2 SDKs:");
  CHECK_CONTAINS(result.out, "MacOSX10.14.sdk");
  CHECK_CONTAINS(result.out, "MacOSX10.15.sdk");
}

TEST("only the SDK of macOS can be asked for") {
  const std::string dir = freshDirectory("clt-ios");
  harness::Result result = runTool({"-p", "ios", "-o", dir,
                                    input("clt-mojave")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "only the SDK of macOS");
  CHECK(filesIn(dir).empty());

  // An explicit list with another platform is refused too.
  result = runTool({"-p", "macos,ios", "-o", dir, input("clt-mojave")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "no SDK of ios found");
  result = runTool({"-p", "all,tvos,ios", "-o", dir, input("clt-mojave")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "no SDK of tvos, ios found");
  CHECK(filesIn(dir).empty());

  // Without -p, with -p all and with -p macos the macOS SDK is written: "all"
  // is the platforms that the image has.
  for (const std::vector<std::string> &platform :
       {std::vector<std::string>(), std::vector<std::string>{"-p", "all"},
        std::vector<std::string>{"-p", "macos"}}) {
    ut::Context context(platform.empty() ? "no -p" : platform[1]);
    const std::string out = freshDirectory("clt-default");
    std::vector<std::string> args = platform;
    args.push_back("-o");
    args.push_back(out);
    args.push_back(input("clt-mojave"));
    result = runTool(args);
    CHECK_EQ(result.status, 0);
    CHECK_EQ(filesIn(out).size(), 1u);
  }
}

TEST("an image without an SDK says so") {
  for (const char *name : {"clt-no-sdk", "clt-pbzx-no-sdk", "clt-2012"}) {
    ut::Context context(name);
    const std::string dir = freshDirectory(std::string("clt-nosdk-") + name);
    harness::Result result = runTool({"-o", dir, input(name)});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "has no SDK");
    CHECK_CONTAINS(result.err, "Xcode 8.2 or later");
    CHECK(filesIn(dir).empty());
    result = runTool({"-l", input(name)});
    CHECK_EQ(result.status, 1);
  }
}

TEST("a wrong checksum of a package is an error unless --no-verify") {
  const std::string dir = freshDirectory("clt-damaged");
  harness::Result result = runTool({"-o", dir,
                                    input("clt-damaged")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "checksum of CLTools_SDK_0.pkg is wrong");
  CHECK(filesIn(dir).empty());

  result = runTool({"--no-verify", "-o", dir,
                    input("clt-damaged")});
  CHECK_EQ(result.status, 0);
  checkTarballs("clt-damaged", dir);
}

TEST("the report says which checksums were compared") {
  for (const char *name : {"clt-upper", "clt-no-checksums"}) {
    ut::Context context(name);
    const std::string dir = freshDirectory(std::string("sums-") + name);
    harness::Result result = runTool({"-o", dir, input(name)});
    CHECK_EQ(result.status, 0);
    CHECK_CONTAINS(result.err,
                   std::string("Checksums of the packages (SHA-1): ") +
                       (name == std::string("clt-upper")
                            ? "ok\n"
                            : "the packages have none\n"));
    checkTarballs(name, dir);
  }

  const std::string dir = freshDirectory("sums-short");
  harness::Result result = runTool({"-o", dir, input("clt-short-checksums")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "is wrong");
  CHECK(filesIn(dir).empty());
}

TEST("a damaged payload is not taken for one that is not needed") {
  const char *const cases[][2] = {
      {"clt-broken-payload", "CLTools_SDK_9.pkg: damaged: "},
      {"clt-broken-tools", "CLTools_Executables.pkg: damaged: "},
      {"clt-big-chunk",
       "CLTools_SDK_9.pkg: damaged: invalid size of a pbzx chunk"}};

  for (const auto &entry : cases) {
    ut::Context context(entry[0]);
    const std::string dir = freshDirectory(entry[0]);
    harness::Result result = runTool({"-o", dir, input(entry[0])});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, entry[1]);
    CHECK(filesIn(dir).empty());
  }
}

TEST("a disk image of the old Xcode without a Command Line Tools package is "
     "not taken for one") {
  harness::Result result = runTool({"-o", freshDirectory("clt-not"),
                                    input("not-clt")});
  CHECK_EQ(result.status, 1);
  CHECK_NOT_CONTAINS(result.err, "Command Line Tools");
}

// A signed package cannot be made here (see xip.cpp); the packages of the
// fixtures are not signed, which is what the option must refuse before it
// writes anything. The disk image itself is accepted as an input.
TEST("--verify-signature refuses unsigned packages of a Command Line Tools "
     "image") {
  for (const char *name : {"clt-mojave", "clt-loose"}) {
    ut::Context context(name);
    const std::string dir = freshDirectory(std::string("clt-sig-") + name);
    harness::Result result =
        runTool({"--verify-signature", "-o", dir, input(name)});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "not signed: the archive has no RSA or CMS "
                               "signature");
    CHECK_NOT_CONTAINS(result.err, "supports only");
    CHECK(filesIn(dir).empty());

    result = runTool({"--verify-signature", "-l", input(name)});
    CHECK_EQ(result.status, 1);
    CHECK_EQ(result.out, "");
  }

  // Another disk image is still refused.
  harness::Result other = runTool({"--verify-signature", "-o",
                                   freshDirectory("clt-sig-other"),
                                   input("not-clt")});
  CHECK_EQ(other.status, 1);
  CHECK_CONTAINS(other.err, "missing Xcode.app signature inputs");
}
