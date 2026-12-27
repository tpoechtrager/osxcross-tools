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
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "harness/tarcheck.h"
#include "harness/tool.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

using harness::filesIn;
using harness::freshDirectory;
using harness::runTool;

typedef std::vector<std::string> Strings;
typedef std::vector<uint8_t> Bytes;

#ifdef _WIN32

TEST("a directory is not an input on Windows") {
  harness::Result result = runTool({"-l", ut::tmpDir()});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "not supported on Windows");
}

#else

// The bytes of a file of the tree: a pattern that depends on the seed, so that
// files with other seeds differ.
std::string bytesOf(size_t size, unsigned seed) {
  std::string data(size, 'x');

  for (size_t i = 0; i < size; i++)
    data[i] = static_cast<char>('a' + (i * 7 + seed + i / 251) % 26);

  return data;
}

void setTime(const std::string &path, long seconds) {
  struct timespec times[2];
  times[0].tv_sec = times[1].tv_sec = seconds;
  times[0].tv_nsec = times[1].tv_nsec = 0;
  // utimensat(), as OpenBSD has no lutimes().
  REQUIRE(!utimensat(AT_FDCWD, path.c_str(), times, AT_SYMLINK_NOFOLLOW));
}

void put(const std::string &path, const std::string &content,
         unsigned mode = 0644, long time = 1700000000) {
  REQUIRE(ut::writeFile(path, content, mode));
  REQUIRE(!chmod(path.c_str(), mode));
  setTime(path, time);
}

// The directories keep their times: set them last (see finish()).
std::vector<std::pair<std::string, long> > directoryTimes;

void directory(const std::string &path, unsigned mode, long time) {
  REQUIRE(ut::makeDirs(path));
  REQUIRE(!chmod(path.c_str(), mode));
  directoryTimes.push_back(std::make_pair(path, time));
}

void finish() {
  for (size_t i = directoryTimes.size(); i-- > 0;)
    setTime(directoryTimes[i].first, directoryTimes[i].second);

  directoryTimes.clear();
}

// An SDK in an SDKs directory: files, links, an empty directory, a hard link
// and a file that is larger than what the tool reads ahead.
void makeSdk(const std::string &sdkDir, const std::string &name, unsigned seed,
             bool libcxx) {
  const std::string root = sdkDir + "/" + name;
  directory(root, 0755, 1690000000 + seed);
  directory(root + "/usr/include", 0755, 1690000100);
  directory(root + "/usr/lib", 0700, 1690000200);
  directory(root + "/System/Library/Frameworks/Foo.framework/Versions/A", 0755,
            1690000300);
  put(root + "/usr/include/stdio.h", bytesOf(100, seed));
  put(root + "/usr/include/empty.h", "", 0644, 1600000000);
  put(root + "/usr/lib/libSystem.tbd", bytesOf(5000, seed + 1), 0444);
  put(root + "/usr/lib/big.bin", bytesOf(5u << 20, seed + 2), 0755);
  put(root + "/System/Library/Frameworks/Foo.framework/Versions/A/Foo.tbd",
      bytesOf(300, seed + 3), 0644, 1650000000);
  REQUIRE(!link((root + "/usr/include/stdio.h").c_str(),
                (root + "/usr/include/stdio-hard.h").c_str()));
  REQUIRE(ut::makeSymlink("A",
                          root + "/System/Library/Frameworks/Foo.framework/"
                                 "Versions/Current"));
  REQUIRE(ut::makeSymlink("../../../usr/include/stdio.h",
                          root + "/usr/lib/link.h"));
  REQUIRE(ut::makeSymlink("/System/Library", root + "/usr/lib/absolute"));
  directory(root + "/usr/share/empty-directory", 0755, 1690000400);

  if (libcxx) {
    directory(root + "/usr/include/c++/v1", 0755, 1690000500);
    put(root + "/usr/include/c++/v1/version", "SDK libc++ " +
                                                  std::to_string(seed));
  }
}

// The files of a toolchain that go into the SDKs, and one that does not.
void makeToolchain(const std::string &toolchain) {
  directory(toolchain + "/usr/include/c++/v1", 0755, 1680000000);
  directory(toolchain + "/usr/include/c++/v1/__algorithm", 0755, 1680000001);
  put(toolchain + "/usr/include/c++/v1/version", "toolchain libc++");
  put(toolchain + "/usr/include/c++/v1/algorithm", bytesOf(2000, 90));
  put(toolchain + "/usr/include/c++/v1/__algorithm/min.h", bytesOf(70, 91),
      0644, 1680000002);
  REQUIRE(ut::makeSymlink("algorithm",
                          toolchain + "/usr/include/c++/v1/alias"));
  directory(toolchain + "/usr/share/man/man1", 0755, 1680000003);
  put(toolchain + "/usr/share/man/man1/ls.1", bytesOf(500, 92));
  directory(toolchain + "/usr/bin", 0755, 1680000004);
  put(toolchain + "/usr/bin/clang", bytesOf(900, 93), 0755);
}

const char *const Developer = "/Contents/Developer";

// An Xcode application: the macOS SDK with the aliases of a real one, an iOS
// SDK with libc++ headers of its own and one without, and a toolchain.
std::string makeXcode(const std::string &name, const std::string &app) {
  const std::string root = ut::tmpDir() + "/" + name;
  ut::removeAll(root);
  const std::string developer = root + "/" + app + Developer;
  const std::string macOS =
      developer + "/Platforms/MacOSX.platform/Developer/SDKs";
  const std::string iOS =
      developer + "/Platforms/iPhoneOS.platform/Developer/SDKs";
  const std::string simulator =
      developer + "/Platforms/iPhoneSimulator.platform/Developer/SDKs";
  makeSdk(macOS, "MacOSX15.4.sdk", 1, false);
  REQUIRE(ut::makeSymlink("MacOSX15.4.sdk", macOS + "/MacOSX.sdk"));
  REQUIRE(ut::makeSymlink("MacOSX15.4.sdk", macOS + "/MacOSX15.sdk"));
  makeSdk(iOS, "iPhoneOS18.5.sdk", 2, true);
  REQUIRE(ut::makeSymlink("iPhoneOS18.5.sdk", iOS + "/iPhoneOS.sdk"));
  makeSdk(simulator, "iPhoneSimulator18.5.sdk", 3, false);
  REQUIRE(ut::makeSymlink("iPhoneSimulator18.5.sdk",
                          simulator + "/iPhoneSimulator.sdk"));
  makeToolchain(developer + "/Toolchains/XcodeDefault.xctoolchain");
  // Other parts of an Xcode that are not read.
  put(developer + "/usr/bin/xcodebuild", bytesOf(40, 1), 0755);
  put(root + "/" + app + "/Contents/Info.plist", "<plist/>");
  finish();
  return root + "/" + app;
}

std::string toolchainOf(const std::string &app) {
  return app + Developer + "/Toolchains/XcodeDefault.xctoolchain";
}

std::string sdksOf(const std::string &app, const std::string &platform) {
  return app + Developer + "/Platforms/" + platform +
         ".platform/Developer/SDKs";
}

// The tarball of an SDK is the SDK directory plus what the toolchain adds.
void checkTarball(const std::string &dir, const std::string &name,
                  const std::string &source, const Strings &options) {
  ut::Context context(name);
  std::string problems;
  const std::string tarball = dir + "/" + name + ".tar.xz";
  CHECK(harness::compareTreeTar(tarball, name, source, options, problems));
  CHECK_CONTAINS(problems, " 0 problems");
}

Strings libcxx(const std::string &app) {
  return {"--add", toolchainOf(app) + "/usr/include/c++/v1:usr/include/c++/v1"};
}

Strings libcxxAndMan(const std::string &app) {
  Strings options = libcxx(app);
  options.push_back("--add-contents");
  options.push_back(toolchainOf(app) + "/usr/share/man:usr/share/man");
  return options;
}

TEST("the SDKs of an installed Xcode are the files of the tree") {
  const std::string app = makeXcode("xcode-all", "Xcode.app");
  const std::string dir = freshDirectory("installed-all");
  harness::Result result = runTool({"-o", dir, app});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "Reading " + app);
  CHECK_CONTAINS(result.err, "Found 3 SDKs in Xcode.app, writing all to");
  CHECK(filesIn(dir) == (Strings{"MacOSX15.4.sdk.tar.xz",
                                 "iPhoneOS18.5.sdk.tar.xz",
                                 "iPhoneSimulator18.5.sdk.tar.xz"}));
  // The macOS SDK gets libc++ headers and the manual pages, the simulator SDK
  // the libc++ headers, and the iOS SDK keeps its own.
  checkTarball(dir, "MacOSX15.4.sdk", sdksOf(app, "MacOSX") + "/MacOSX15.4.sdk",
               libcxxAndMan(app));
  checkTarball(dir, "iPhoneOS18.5.sdk",
               sdksOf(app, "iPhoneOS") + "/iPhoneOS18.5.sdk", Strings());
  checkTarball(dir, "iPhoneSimulator18.5.sdk",
               sdksOf(app, "iPhoneSimulator") + "/iPhoneSimulator18.5.sdk",
               libcxx(app));
}

TEST("the Contents/Developer directory of an Xcode is the same input") {
  const std::string app = makeXcode("xcode-developer", "Xcode-16.4.app");
  const std::string first = freshDirectory("installed-app");
  const std::string second = freshDirectory("installed-developer");
  harness::Result result = runTool({"-p", "macos", "--reproducible", "-o",
                                    first, app});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "Found 3 SDKs in Xcode-16.4.app, writing 1");
  result = runTool({"-p", "macos", "--reproducible", "-o", second,
                    app + Developer});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "Found 3 SDKs in Xcode-16.4.app, writing 1");
  std::string problems;
  CHECK(harness::compareTreeTar(second + "/MacOSX15.4.sdk.tar.xz",
                                "MacOSX15.4.sdk",
                                sdksOf(app, "MacOSX") + "/MacOSX15.4.sdk",
                                [&] {
                                  Strings options = libcxxAndMan(app);
                                  options.push_back("--reproducible");
                                  return options;
                                }(),
                                problems));
  CHECK_CONTAINS(problems, " 0 problems");
  Bytes x, y;
  REQUIRE(util::readFile(first + "/MacOSX15.4.sdk.tar.xz", x));
  REQUIRE(util::readFile(second + "/MacOSX15.4.sdk.tar.xz", y));
  CHECK(x == y);
}

// The Command Line Tools: the SDKs of macOS in /SDKs with aliases, libc++
// headers and manual pages in usr, and the tools.
std::string makeTools(const std::string &name) {
  const std::string base = ut::tmpDir() + "/" + name;
  ut::removeAll(base);
  const std::string root = base + "/Library/Developer/CommandLineTools";
  makeSdk(root + "/SDKs", "MacOSX15.4.sdk", 4, false);
  makeSdk(root + "/SDKs", "MacOSX14.sdk", 5, true);
  REQUIRE(ut::makeSymlink("MacOSX15.sdk", root + "/SDKs/MacOSX.sdk"));
  REQUIRE(ut::makeSymlink("MacOSX15.4.sdk", root + "/SDKs/MacOSX15.sdk"));
  makeToolchain(root);
  put(root + "/Library/Frameworks/Foo.txt", bytesOf(10, 7));
  finish();
  return base;
}

TEST("the Command Line Tools directory gives its SDKs, without man pages") {
  const std::string base = makeTools("tools-all");
  const std::string root = base + "/Library/Developer/CommandLineTools";
  const Strings libcxxOfTools = {"--add", root +
                                              "/usr/include/c++/v1:usr/include/"
                                              "c++/v1"};
  std::string first;

  // The directory itself, and the directory that has it below Library.
  for (const std::string &input : {root, base}) {
    ut::Context context(input);
    const std::string dir = freshDirectory("installed-tools");
    harness::Result result = runTool({"-o", dir, input});
    CHECK_EQ(result.status, 0);
    CHECK_CONTAINS(result.err,
                   "Found 2 SDKs in the Command Line Tools, writing all");
    CHECK(filesIn(dir) ==
          (Strings{"MacOSX14.sdk.tar.xz", "MacOSX15.4.sdk.tar.xz"}));
    checkTarball(dir, "MacOSX15.4.sdk", root + "/SDKs/MacOSX15.4.sdk",
                 libcxxOfTools);
    checkTarball(dir, "MacOSX14.sdk", root + "/SDKs/MacOSX14.sdk", Strings());
  }

  harness::Result result = runTool({"--list", root});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "The Command Line Tools has 2 SDKs:");
  CHECK_CONTAINS(result.out, "MacOSX15.4.sdk");
  CHECK_CONTAINS(result.out, "MacOSX14.sdk");
}

TEST("the Command Line Tools have the SDK of macOS only") {
  const std::string root =
      makeTools("tools-platform") + "/Library/Developer/CommandLineTools";
  const std::string dir = freshDirectory("installed-tools-ios");
  harness::Result result = runTool({"-p", "ios", "-o", dir, root});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "only the SDK of macOS");
  CHECK(filesIn(dir).empty());
  result = runTool({"-p", "macos", "-o", dir, root});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(filesIn(dir).size(), 2u);
}

TEST("listing an Xcode directory names the SDKs and the options") {
  const std::string app = makeXcode("xcode-list", "Xcode.app");
  harness::Result result = runTool({"--list", app});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "Xcode.app has 3 SDKs:");
  CHECK_CONTAINS(result.out, "MacOSX15.4.sdk");
  CHECK_CONTAINS(result.out, "-p ios-simulator");
  CHECK_CONTAINS(result.out, "-p macos");
}

TEST("the same bytes with any number of threads") {
  const std::string app = makeXcode("xcode-threads", "Xcode.app");
  const std::string base = freshDirectory("installed-threads-1");
  REQUIRE(runTool({"--reproducible", "-j", "1", "-o", base, app}).status == 0);
  std::string problems;
  CHECK(harness::compareTreeTar(
      base + "/iPhoneSimulator18.5.sdk.tar.xz", "iPhoneSimulator18.5.sdk",
      sdksOf(app, "iPhoneSimulator") + "/iPhoneSimulator18.5.sdk",
      [&] {
        Strings options = libcxx(app);
        options.push_back("--reproducible");
        return options;
      }(),
      problems));
  CHECK_CONTAINS(problems, " 0 problems");

  for (const char *jobs : {"2", "3", "16"}) {
    ut::Context context(std::string("-j") + jobs);
    const std::string dir = freshDirectory(std::string("installed-threads-") +
                                           jobs);
    REQUIRE(runTool({"--reproducible", "-j", jobs, "-o", dir, app}).status ==
            0);
    REQUIRE(filesIn(dir) == filesIn(base));

    for (const std::string &file : filesIn(base)) {
      Bytes x, y;
      REQUIRE(util::readFile(base + "/" + file, x));
      REQUIRE(util::readFile(dir + "/" + file, y));
      CHECK(x == y);
    }
  }
}

TEST("only the SDKs that are written are read") {
  const std::string app = makeXcode("xcode-unreadable", "Xcode.app");
  const std::string secret =
      sdksOf(app, "iPhoneOS") + "/iPhoneOS18.5.sdk/usr/lib/libSystem.tbd";
  REQUIRE(!chmod(secret.c_str(), 0));
  const std::string dir = freshDirectory("installed-unreadable");
  harness::Result result = runTool({"-p", "macos", "-o", dir, app});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(filesIn(dir).size(), 1u);

  // The SDK that has the file fails, and leaves no tarball behind. root reads
  // any file.
  if (geteuid() != 0) {
    const std::string failed = freshDirectory("installed-unreadable-fail");
    result = runTool({"-p", "ios", "-o", failed, app});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "libSystem.tbd");
    CHECK_CONTAINS(result.err, "Permission denied");
    CHECK(filesIn(failed).empty());
  }

  REQUIRE(!chmod(secret.c_str(), 0444));
}

TEST("a directory that is not an Xcode is refused") {
  const std::string root = ut::tmpDir() + "/not-xcode";
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root + "/usr/bin"));
  REQUIRE(ut::writeFile(root + "/usr/bin/tool", "x"));
  const std::string dir = freshDirectory("installed-nothing");
  harness::Result result = runTool({"-o", dir, root});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, root + ": not an Xcode application");
  CHECK_CONTAINS(result.err, "Command Line Tools directory");
  CHECK(filesIn(dir).empty());

  // An Xcode without an SDK of macOS.
  const std::string empty = ut::tmpDir() + "/xcode-empty/Xcode.app";
  ut::removeAll(ut::tmpDir() + "/xcode-empty");
  REQUIRE(ut::makeDirs(empty + Developer + "/Platforms"));
  result = runTool({"-o", dir, empty});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "no SDK of macOS found");
  CHECK(filesIn(dir).empty());
}

TEST("a link to an Xcode, an existing tarball and -f") {
  const std::string app = makeXcode("xcode-link", "Xcode.app");
  const std::string alias = ut::tmpDir() + "/xcode-link/Xcode-alias.app";
  REQUIRE(ut::makeSymlink(app, alias));
  const std::string dir = freshDirectory("installed-link");
  harness::Result result = runTool({"-p", "macos", "-o", dir, alias});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "Found 3 SDKs in Xcode-alias.app");
  checkTarball(dir, "MacOSX15.4.sdk", sdksOf(app, "MacOSX") + "/MacOSX15.4.sdk",
               libcxxAndMan(app));

  result = runTool({"-p", "macos", "-o", dir, alias});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "exists (use -f to overwrite it)");
  result = runTool({"-f", "-p", "macos", "-o", dir, alias});
  CHECK_EQ(result.status, 0);
}

#endif

} // unnamed namespace
