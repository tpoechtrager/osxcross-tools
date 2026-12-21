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
#include <cstdlib>
#include <sstream>

#include "common/base/util/file.h"
#include "common/crypto/builtin/sha.h"
#include "common/tests/harness/fixtures.h"
#include "common/tests/harness/known-archives.h"
#include "harness/tarcheck.h"
#include "harness/tool.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

using harness::filesIn;
using harness::freshDirectory;
using harness::runTool;

typedef std::vector<uint8_t> Bytes;

std::string image(const std::string &name) {
  return ut::dataDir() + "/dmg/" + name + ".in";
}

std::string expectation(const std::string &name, const std::string &sdk) {
  return ut::dataDir() + "/dmg/" + name + "." + sdk + ".expect";
}

// The names of the SDKs of "-p all" and of one platform.
std::vector<std::string> sdkNames(const std::string &name) {
  std::string text;
  REQUIRE(ut::readFile(ut::dataDir() + "/dmg/" + name + ".plan", text));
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
                            expectation(name, sdk), problems));

    if (!problems.empty() && problems.find(" 0 problems") == std::string::npos)
      FAIL(problems);
  }
}

} // unnamed namespace

// The disk images are written by tests/scripts/fixtures/dmg.py: the made-up
// Xcodes of the .xip tests in HFS+ volumes, with hard links, symbolic links
// and aliases of SDKs, and the same expectation as for the .xip.
TEST("an Xcode in a disk image gives the same tarballs as the .xip") {
  for (const char *name :
       {"dmg-tree", "dmg-beta-only", "dmg-beta-and-release", "dmg-names",
        "dmg-toolchain-lib", "dmg-toolchain-both", "dmg-toolchain-none"}) {
    ut::Context context(name);
    const std::string dir = freshDirectory(std::string("out-") + name);
    harness::Result result = runTool({"-p", "all", "-o", dir, image(name)});
    CHECK_EQ(result.status, 0);
    CHECK_CONTAINS(result.err, "Reading ");
    checkTarballs(name, dir);
  }
}

// The fixtures are not signed. With the table of known archives replaced by
// one that has the file, the option passes it and the tarballs are as without
// it.
TEST("--verify-signature passes a disk image that is a known archive") {
  const char *const line =
      "Known archive: ok (Xcode 3.1, 9M2199; SHA-256 matches, confirmed by "
      "xcodereleases)";
  const char *const forkLine =
      "Known archive: ok (Xcode 3.1, 9M2199; SHA-256 matches, confirmed by "
      "xcodereleases; data fork of a MacBinary file)";

  // Of a MacBinary file the data fork is looked up, not the file.
  for (const char *name : {"dmg-tree", "dmg-macbinary"}) {
    ut::Context context(name);
    const bool fork = std::string(name) == "dmg-macbinary";
    const std::string dir = freshDirectory(std::string("known-") + name);
    harness::KnownArchiveFixture known(image(name), /*right=*/true, fork);
    harness::Result result =
        runTool({"--verify-signature", "-p", "all", "-o", dir, image(name)});
    CHECK_EQ(result.status, 0);
    CHECK_CONTAINS(result.err, fork ? forkLine : line);
    checkTarballs("dmg-tree", dir);

    // Without the option the table is not looked at.
    const std::string plain = freshDirectory(std::string("plain-") + name);
    result = runTool({"-p", "all", "-o", plain, image(name)});
    CHECK_EQ(result.status, 0);
    CHECK_NOT_CONTAINS(result.err, "Known archive");
  }

  // Another hash of the same size, and a size that is not in the table, keep
  // the refusal and write nothing.
  for (const char *name : {"dmg-tree", "dmg-macbinary"}) {
    ut::Context context(name);
    const bool fork = std::string(name) == "dmg-macbinary";
    const std::string dir = freshDirectory(std::string("unknown-") + name);
    {
      harness::KnownArchiveFixture other(image(name), /*right=*/false, fork);
      harness::Result result =
          runTool({"--verify-signature", "-o", dir, image(name)});
      CHECK_EQ(result.status, 1);
      CHECK_CONTAINS(result.err, "missing Xcode.app signature inputs");
      CHECK_NOT_CONTAINS(result.err, "Known archive");
      CHECK(filesIn(dir).empty());
    }

    harness::KnownArchiveFixture elsewhere(image("dmg-names"));
    harness::Result result =
        runTool({"--verify-signature", "-o", dir, image(name)});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "missing Xcode.app signature inputs");
    CHECK(filesIn(dir).empty());
  }

  // The hash of the MacBinary file as a whole is not the hash of its fork.
  const std::string dir = freshDirectory("known-whole-macbinary");
  harness::KnownArchiveFixture whole(image("dmg-macbinary"));
  harness::Result result = runTool({"--verify-signature", "-o", dir,
                                    image("dmg-macbinary")});
  CHECK_EQ(result.status, 1);
  CHECK_NOT_CONTAINS(result.err, "Known archive");
}

TEST("a disk image in a MacBinary file is read from its data fork") {
  // The same image as dmg-tree, with a MacBinary III header, padding and a
  // resource fork (tests/scripts/fixtures/dmg.py).
  const std::string dir = freshDirectory("dmg-macbinary");
  harness::Result result = runTool({"-v", "-p", "all", "-o", dir,
                                    image("dmg-macbinary")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "MacBinary file: the data fork of ");
  CHECK_CONTAINS(result.err, "Found 4 SDKs in Xcode.app, writing all");
  checkTarballs("dmg-tree", dir);

  // The header has a wrong CRC: the file is not a disk image.
  const std::string bad = freshDirectory("dmg-macbinary-bad");
  result = runTool({"-p", "all", "-o", bad, image("dmg-macbinary-damaged")});
  CHECK_EQ(result.status, 1);
  CHECK_NOT_CONTAINS(result.err, "MacBinary");
  CHECK(filesIn(bad).empty());
}

TEST("a file of more than 4 MiB is read in pieces, with any number of "
     "threads") {
  const std::string base = freshDirectory("dmg-big-1");
  REQUIRE(runTool({"-p", "all", "-j", "1", "-o", base, image("dmg-big")})
              .status == 0);
  checkTarballs("dmg-big", base);

  for (const char *jobs : {"2", "8"}) {
    ut::Context context(std::string("-j") + jobs);
    const std::string dir = freshDirectory(std::string("dmg-big-") + jobs);
    REQUIRE(runTool({"-p", "all", "-j", jobs, "-o", dir, image("dmg-big")})
                .status == 0);

    for (const std::string &name : filesIn(base))
      CHECK(harness::loadFile(base + "/" + name) ==
            harness::loadFile(dir + "/" + name));
  }
}

TEST("a disk image with too many SDK directories is refused") {
  const std::string dir = freshDirectory("dmg-flood");
  harness::Result result = runTool({"-p", "all", "-o", dir,
                                    image("dmg-sdk-flood")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "more SDK directories than this tool handles");
  CHECK(filesIn(dir).empty());
}

TEST("a disk image with a path that leaves its SDK is refused") {
  const std::string dir = freshDirectory("dmg-dotdot");
  harness::Result result = runTool({"-p", "all", "-o", dir,
                                    image("dmg-path-dotdot")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "unsafe path in the input: ");
  CHECK(filesIn(dir).empty());
}

TEST("a disk image shows its progress and the compression") {
  setenv("XC_SDK_GEN_PROGRESS_MS", "0", 1);
  harness::Result table = runTool({"--level", "0", "-p", "all", "-o",
                                   freshDirectory("dmg-pace-table"),
                                   image("dmg-big")}, true, true);
  harness::Result line = runTool({"--level", "0", "-p", "all", "-o",
                                  freshDirectory("dmg-pace-line"),
                                  image("dmg-big")}, true, false);
  unsetenv("XC_SDK_GEN_PROGRESS_MS");
  CHECK_EQ(table.status, 0);
  CHECK_EQ(line.status, 0);
  CHECK_CONTAINS(table.err, "Extracting: ");
  CHECK_CONTAINS(table.err, "writing");
  CHECK_CONTAINS(line.err, "\r  Extracting: ");
  CHECK_CONTAINS(line.err, " compressed, ");
}

TEST("the tarballs from a disk image do not depend on the number of threads") {
  const std::string base = freshDirectory("dmg-bytes-1");
  REQUIRE(runTool({"-p", "all", "-j", "1", "-o", base, image("dmg-tree")})
              .status == 0);

  for (const char *jobs : {"2", "3", "8", "16"}) {
    ut::Context context(std::string("-j") + jobs);
    const std::string dir = freshDirectory(std::string("dmg-bytes-") + jobs);
    REQUIRE(runTool({"-p", "all", "-j", jobs, "-o", dir, image("dmg-tree")})
                .status == 0);
    CHECK(filesIn(dir) == filesIn(base));

    for (const std::string &file : filesIn(base)) {
      Bytes a, b;
      REQUIRE(util::readFile(base + "/" + file, a));
      REQUIRE(util::readFile(dir + "/" + file, b));
      CHECK(a == b);
    }
  }
}

TEST("--reproducible and --list work for a disk image") {
  const std::string one = freshDirectory("dmg-repro-1");
  const std::string two = freshDirectory("dmg-repro-2");
  REQUIRE(runTool({"--reproducible", "-p", "all", "-j", "1", "-o", one,
                   image("dmg-tree")}).status == 0);
  REQUIRE(runTool({"--reproducible", "-p", "all", "-j", "8", "-o", two,
                   image("dmg-tree")}).status == 0);
  CHECK(filesIn(one) == filesIn(two));

  for (const std::string &file : filesIn(one)) {
    Bytes a, b;
    REQUIRE(util::readFile(one + "/" + file, a));
    REQUIRE(util::readFile(two + "/" + file, b));
    CHECK(a == b);
  }

  harness::Result result = runTool({"--list", image("dmg-tree")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "Xcode.app has 4 SDKs:");
  CHECK_CONTAINS(result.out, "  MacOSX27.3.sdk            -p macos\n");
  CHECK_CONTAINS(result.out, "  iPhoneOS27.3.sdk          -p ios\n");
}

TEST("an image without SDKs of macOS can be listed and written") {
  harness::Result result = runTool({"-o", freshDirectory("dmg-nomac"),
                                    image("dmg-no-macos")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "no SDK of macOS");

  const std::string dir = freshDirectory("dmg-nomac-ios");
  result = runTool({"-p", "ios", "-o", dir, image("dmg-no-macos")});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(filesIn(dir).size(), 1u);
}

TEST("installer packages of an old image are copied as they are") {
  const std::string dir = freshDirectory("dmg-packages");
  harness::Result result = runTool({"-v", "-o", dir, image("dmg-packages")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "Found 3 SDKs in the disk image, writing all");
  CHECK_CONTAINS(result.err, "MacOSX10.5.pkg");
  CHECK_CONTAINS(result.err, "copied as it is");
  CHECK_CONTAINS(result.err, "Done: 3 files, ");

  // The packages of the script: MacOSX<digit>*.pkg files that are not
  // patches (a directory, the plug-in, a patch and an iOS package are not).
  std::string text;
  REQUIRE(ut::readFile(ut::dataDir() + "/dmg/dmg-packages.pkgs", text));
  std::istringstream stream(text);
  std::string line;
  std::vector<std::string> names;

  while (std::getline(stream, line)) {
    const size_t tab = line.find('\t');
    names.push_back(line.substr(0, tab));
    Bytes data;
    REQUIRE(util::readFile(dir + "/" + line.substr(0, tab), data));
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

    CHECK_EQ(hex, line.substr(tab + 1));
  }

  CHECK(filesIn(dir) == names);
  CHECK_EQ(names.size(), 3u);

  // Another platform has no SDKs in such an image, which is a warning.
  result = runTool({"-p", "macos,ios", "-o", freshDirectory("dmg-pkg-ios"),
                    image("dmg-packages")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "this Xcode has no SDK of iPhoneOS");
}

TEST("an image without an application or packages is an error") {
  const std::string dir = freshDirectory("dmg-nothing");
  harness::Result result = runTool({"-o", dir, image("dmg-nothing")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "no Xcode application");
  CHECK(filesIn(dir).empty());
}

TEST("a disk image and an .xip are told apart by their bytes") {
  // The same Xcode as .xip and as disk image: also with the wrong names.
  const std::string xipCopy = ut::tmpDir() + "/looks-like.dmg";
  Bytes xip;
  REQUIRE(util::readFile(ut::dataDir() + "/xip/tree.in", xip));
  REQUIRE(util::writeFile(xipCopy, xip));
  const std::string dmgCopy = ut::tmpDir() + "/looks-like.xip";
  Bytes dmg;
  REQUIRE(util::readFile(image("dmg-tree"), dmg));
  REQUIRE(util::writeFile(dmgCopy, dmg));

  for (const std::string &path : {xipCopy, dmgCopy}) {
    harness::Result result = runTool({"-l", path});
    CHECK_EQ(result.status, 0);
    CHECK_CONTAINS(result.out, "Xcode.app has 4 SDKs:");
  }

  // Neither of them.
  const std::string other = ut::tmpDir() + "/other.dmg";
  REQUIRE(util::writeFile(other, Bytes(5000, 'x')));
  harness::Result result = runTool({"-l", other});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "XAR");
}

TEST("a damaged disk image gives an error and no files") {
  Bytes data;
  REQUIRE(util::readFile(image("dmg-tree"), data));
  uint32_t state = 99;
  size_t failed = 0;

  for (int round = 0; round < 12; round++) {
    Bytes bad = data;

    // The volume is in the data fork; its metadata is near the start.
    for (int i = 0; i < 6; i++) {
      state = state * 1103515245u + 12345u;
      bad[(state >> 4) % (bad.size() - 600)] ^= 0x41;
    }

    const std::string path = ut::tmpDir() + "/damaged.dmg";
    REQUIRE(util::writeFile(path, bad));
    const std::string dir = freshDirectory("dmg-damaged");
    harness::Result result = runTool({"-p", "all", "-o", dir, path});

    if (result.status != 0) {
      failed++;
      CHECK_EQ(result.status, 1);
      CHECK(filesIn(dir).empty());
    }
  }

  CHECK(failed > 0);
}
