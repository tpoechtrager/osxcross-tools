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

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/crypto/builtin/sha.h"
#include "harness/tool.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

using harness::filesIn;
using harness::freshDirectory;
using harness::runTool;

typedef std::vector<uint8_t> Bytes;

std::string image(const std::string &name) {
  return ut::dataDir() + "/installer/" + name + ".in";
}

std::string sha256(const Bytes &data) {
  crypto::builtin::Sha256 sha;
  sha.update(data.data(), data.size());
  uint8_t digest[crypto::builtin::Sha256::DigestSize];
  sha.finish(digest);
  static const char Digits[] = "0123456789abcdef";
  std::string hex;

  for (uint8_t byte : digest) {
    hex += Digits[byte >> 4];
    hex += Digits[byte & 15];
  }

  return hex;
}

// The SHA-256 that the fixture expects for the package 'name'.
std::string expectedHash(const std::string &name) {
  std::string text;
  REQUIRE(ut::readFile(ut::dataDir() + "/installer/lion.pkgs", text));
  std::istringstream stream(text);
  std::string line;

  while (std::getline(stream, line)) {
    if (line.compare(0, name.size() + 1, name + "\t") == 0)
      return line.substr(name.size() + 1);
  }

  FAIL("no expectation for " + name);
  return std::string();
}

// The files that are written must be the packages of the fixture, byte for
// byte (the expectation has the SHA-256 that Python made of them).
void checkPackages(const std::string &dir) {
  std::string text;
  REQUIRE(ut::readFile(ut::dataDir() + "/installer/lion.pkgs", text));
  std::istringstream stream(text);
  std::string line;
  std::vector<std::string> names;

  while (std::getline(stream, line)) {
    const size_t tab = line.find('\t');
    names.push_back(line.substr(0, tab));
    Bytes data;
    REQUIRE(util::readFile(dir + "/" + names.back(), data));
    CHECK_EQ(sha256(data), line.substr(tab + 1));
  }

  CHECK(filesIn(dir) == names);
  CHECK_EQ(names.size(), 2u);
}

} // unnamed namespace

// The images are written by tests/scripts/fixtures/installer.py.
TEST("the SDK packages of the installer for Lion are copied as they are") {
  for (const char *name : {"lion", "lion-lowercase"}) {
    ut::Context context(name);
    const std::string dir = freshDirectory(std::string("out-") + name);
    harness::Result result = runTool({"-v", "-o", dir, image(name)});
    CHECK_EQ(result.status, 0);
    CHECK_CONTAINS(result.err, "the installer of Xcode");
    CHECK_CONTAINS(result.err, "Found 2 SDKs in the disk image, writing all");
    CHECK_CONTAINS(result.err, "Checksum of the installer payload (SHA-1): ok");
    CHECK_CONTAINS(result.err, "Done: 2 files, ");
    checkPackages(dir);
  }

  // The other platforms have no SDK in it, which is a warning.
  harness::Result result = runTool({"-p", "macos,ios", "-o",
                                    freshDirectory("lion-ios"),
                                    image("lion")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "this Xcode has no SDK of iPhoneOS");
}

TEST("the installer for Lion can be listed and an existing file is kept") {
  harness::Result result = runTool({"--list", image("lion")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "The disk image has 2 SDKs:");
  CHECK_CONTAINS(result.out, "MacOSX10.6.pkg");
  CHECK_CONTAINS(result.out, "MacOSX10.7.pkg");
  CHECK_NOT_CONTAINS(result.out, "Patch");
  CHECK_NOT_CONTAINS(result.out, "iPhoneSDK");

  const std::string dir = freshDirectory("lion-exists");
  REQUIRE(runTool({"-o", dir, image("lion")}).status == 0);
  result = runTool({"-o", dir, image("lion")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "exists (use -f to overwrite it)");
  checkPackages(dir);
  CHECK_EQ(runTool({"-f", "-o", dir, image("lion")}).status, 0);
  checkPackages(dir);
}

TEST("the installer for Lion leaves no partial files, and none is written "
     "for other platforms") {
  // The packages are written while the payload is read, under other names.
  const std::string dir = freshDirectory("lion-ios");
  harness::Result result = runTool({"-p", "ios", "-o", dir, image("lion")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "this Xcode has no SDK of iPhoneOS");
  CHECK(filesIn(dir).empty());

  const std::string listed = freshDirectory("lion-listed");
  CHECK_EQ(runTool({"--list", "-o", listed, image("lion")}).status, 0);
  CHECK(filesIn(listed).empty());
}

TEST("the installer for Lion does not touch files with the names of its "
     "temporary files") {
  const std::string dir = freshDirectory("lion-partial");
  REQUIRE(util::makeDirectories(dir));
  const std::string regular = dir + "/.MacOSX10.6.pkg.part";
  const std::string outside = ut::tmpDir() + "/lion-partial-target";
  const std::string link = dir + "/.MacOSX10.7.pkg.part";
  REQUIRE(ut::writeFile(regular, "somebody else's file"));
  REQUIRE(ut::writeFile(outside, "outside file"));
  REQUIRE(platform::makeSymlink(outside, link));

  harness::Result result = runTool({"-o", dir, image("lion")});
  CHECK_EQ(result.status, 0);
  std::string text;
  REQUIRE(ut::readFile(regular, text));
  CHECK_EQ(text, "somebody else's file");
  REQUIRE(ut::readFile(outside, text));
  CHECK_EQ(text, "outside file");
  platform::FileInfo info;
  REQUIRE(platform::getFileInfo(link, false, info));
  CHECK(info.type == platform::FILE_SYMLINK);

  // Only the two files and the packages are left; the packages are right.
  CHECK_EQ(filesIn(dir).size(), 4u);
  REQUIRE(platform::removeFile(regular));
  REQUIRE(platform::removeFile(link));
  checkPackages(dir);

  // A failed run does not delete them either.
  const std::string failing = freshDirectory("lion-partial-failing");
  REQUIRE(util::makeDirectories(failing));
  REQUIRE(ut::writeFile(failing + "/.MacOSX10.6.pkg.part", "kept"));
  result = runTool({"-o", failing, image("lion-damaged")});
  CHECK_EQ(result.status, 1);
  REQUIRE(ut::readFile(failing + "/.MacOSX10.6.pkg.part", text));
  CHECK_EQ(text, "kept");
  CHECK_EQ(filesIn(failing).size(), 1u);
}

TEST("-f replaces a package by a rename and a failed run keeps what it "
     "replaced") {
  const std::string dir = freshDirectory("lion-force-failing");
  REQUIRE(util::makeDirectories(dir + "/MacOSX10.7.pkg"));
  REQUIRE(ut::writeFile(dir + "/MacOSX10.7.pkg/inside", "a directory"));
  REQUIRE(ut::writeFile(dir + "/MacOSX10.6.pkg", "old content"));

  // The second package cannot be put in place, as its name is a directory.
  harness::Result result = runTool({"-f", "-o", dir, image("lion")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "cannot create ");
  CHECK_CONTAINS(result.err, "MacOSX10.7.pkg");

  // The first one replaced the old file and is not deleted with the output
  // of the failed run. No temporary file is left.
  Bytes data;
  REQUIRE(util::readFile(dir + "/MacOSX10.6.pkg", data));
  CHECK_EQ(sha256(data), expectedHash("MacOSX10.6.pkg"));
  CHECK(filesIn(dir) ==
        (std::vector<std::string>{"MacOSX10.6.pkg", "MacOSX10.7.pkg"}));
  CHECK(util::isDirectory(dir + "/MacOSX10.7.pkg"));
  std::string text;
  REQUIRE(ut::readFile(dir + "/MacOSX10.7.pkg/inside", text));
  CHECK_EQ(text, "a directory");

  // Without a conflict -f replaces both and a new file is not an error.
  const std::string other = freshDirectory("lion-force");
  REQUIRE(util::makeDirectories(other));
  REQUIRE(ut::writeFile(other + "/MacOSX10.6.pkg", "old content"));
  CHECK_EQ(runTool({"-f", "-o", other, image("lion")}).status, 0);
  checkPackages(other);
}

TEST("an installer with too many packages is refused as they are found") {
  const std::string dir = freshDirectory("lion-flood");
  harness::Result result = runTool({"-o", dir, image("lion-flood")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "more installer packages than this tool handles");
  CHECK(filesIn(dir).empty());
}

TEST("a wrong SHA-1 of the payload of the installer is an error") {
  const std::string dir = freshDirectory("lion-damaged");
  harness::Result result = runTool({"-o", dir, image("lion-damaged")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "checksum of the installer payload is wrong");
  CHECK(filesIn(dir).empty());

  result = runTool({"--no-verify", "-o", dir, image("lion-damaged")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "not checked (--no-verify)");
  checkPackages(dir);
}

TEST("a checksum of the installer payload that cannot be verified is an error "
     "unless --no-verify is given") {
  for (const char *name :
       {"lion-no-checksum", "lion-md5", "lion-short-checksum"}) {
    ut::Context context(name);
    const std::string dir = freshDirectory(std::string("out-") + name);
    harness::Result result = runTool({"-o", dir, image(name)});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "no SHA-1 checksum that can be verified");
    CHECK_CONTAINS(result.err, "--no-verify");
    CHECK(filesIn(dir).empty());

    result = runTool({"--no-verify", "-o", dir, image(name)});
    CHECK_EQ(result.status, 0);
    CHECK_CONTAINS(result.err, "not checked (--no-verify)");
    checkPackages(dir);
  }
}

TEST("a flat package that is not the installer for Lion is not taken for it") {
  for (const char *name : {"lion-not", "lion-not-gzip"}) {
    ut::Context context(name);
    const std::string dir = freshDirectory(std::string("out-") + name);
    harness::Result result = runTool({"-o", dir, image(name)});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "no Xcode application and no SDK package");
    CHECK(filesIn(dir).empty());
  }
}
