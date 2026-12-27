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
#include <iostream>
// libstdc++ 16's <regex> warns -Wmaybe-uninitialized in its own NFA code
// (regex_automaton.h moves a std::function out of a fresh _State): a false
// positive of GCC. Clang keeps the warning.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#include <regex>
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
#include <set>
#include <sstream>

#ifndef _WIN32
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "common/base/util/file.h"
#include "common/tests/harness/fixtures.h"
#include "common/tests/harness/python.h"
#include "extract/run.h"
#include "harness/tarcheck.h"
#include "harness/tool.h"
#include "program/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

using harness::Result;
using harness::runTool;

std::string xip(const std::string &name) {
  return ut::dataDir() + "/xip/" + name + ".in";
}

std::string expectation(const std::string &name, const std::string &sdk) {
  return ut::dataDir() + "/xip/" + name + "." + sdk + ".expect";
}

// The lines of "-p all": platform and SDK name.
typedef std::vector<std::pair<std::string, std::string> > Plan;

Plan plan(const std::string &name) {
  std::string text;
  REQUIRE(ut::readFile(ut::dataDir() + "/xip/" + name + ".plan", text));
  Plan lines;
  std::istringstream stream(text);
  std::string line;

  while (std::getline(stream, line)) {
    size_t tab = line.find('\t');

    if (tab != std::string::npos)
      lines.push_back(
          std::make_pair(line.substr(0, tab), line.substr(tab + 1)));
  }

  return lines;
}

using harness::filesIn;
using harness::freshDirectory;

std::vector<std::string> files(const std::string &dir) {
  return filesIn(dir);
}

std::string freshDir(const std::string &name) {
  return freshDirectory(name);
}

// Every tarball in 'dir' has what the expectation of its SDK lists.
void checkOutputs(const std::string &caseName, const std::string &dir,
                  const std::vector<std::string> &sdks) {
  std::vector<std::string> want;

  for (const std::string &sdk : sdks)
    want.push_back(sdk + ".tar.xz");

  std::sort(want.begin(), want.end());
  CHECK(files(dir) == want);

  // build.sh of OSXCross takes the file (SDK_TARBALL_REGEX of
  // tools/lib/sdk.sh, which ignores the case).
  const std::regex accepted(
      "^(MacOSX|iPhoneOS|iPhoneSimulator|AppleTVOS|AppleTVSimulator|WatchOS|"
      "WatchSimulator|XROS|XRSimulator)[^/]*\\.(tar\\.(xz|gz|bz2)|zip)$",
      std::regex::extended | std::regex::icase);

  for (const std::string &file : files(dir))
    CHECK(std::regex_match(file, accepted));

  for (const std::string &sdk : sdks) {
    ut::Context context(caseName + " " + sdk);
    std::string problems;
    CHECK(harness::checkTar(dir + "/" + sdk + ".tar.xz",
                            expectation(caseName, sdk), problems));

    if (!problems.empty() && problems.find(" 0 problems") == std::string::npos)
      FAIL(problems);
  }
}

std::vector<std::string> sdkNames(const std::string &caseName,
                                  const std::string &platform = "") {
  std::vector<std::string> names;

  for (const auto &line : plan(caseName)) {
    if (platform.empty() || line.first == platform)
      names.push_back(line.second);
  }

  return names;
}

Bytes bytesOf(const std::string &path) {
  return harness::loadFile(path);
}

} // unnamed namespace

// The .xip files are made by tests/scripts/fixtures/xip.py; what the
// tarballs must contain is computed there from the made-up Xcode by the
// rules of gen_sdk_package.sh.
TEST("all SDKs of the made-up Xcodes come out as the expectation says") {
  const char *cases[] = {"sorted",         "tree",        "tree-seed2",
                         "chunk-512",      "one-chunk",   "toolchain-lib",
                         "toolchain-both", "toolchain-none", "beta-only",
                         "beta-and-release", "checksum-none", "names"};

  for (const char *name : cases) {
    ut::Context context(name);
    const std::string dir = freshDir(std::string("all-") + name);
    Result result =
        runTool({"-p", "all", "-j", "3", "-o", dir, xip(name)});
    CHECK_EQ(result.status, 0);
    CHECK_EQ(result.out, "");
    checkOutputs(name, dir, sdkNames(name));
  }
}

TEST("all SDKs are made without -p, and only macOS with -p macos") {
  const std::string dir = freshDir("default");
  Result result = runTool({"-o", dir, xip("sorted")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "Found 4 SDKs in Xcode.app, writing all to ");
  CHECK_CONTAINS(result.err, "  MacOSX27.3.sdk            write\n");
  CHECK_CONTAINS(result.err, "  iPhoneOS27.3.sdk          write\n");
  checkOutputs("sorted", dir, sdkNames("sorted"));
  CHECK_EQ(files(dir).size(), 4u);

  const std::string macos = freshDir("macos-only");
  result = runTool({"-p", "macos", "-o", macos, xip("sorted")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "Found 4 SDKs in Xcode.app, writing 1 to ");
  CHECK_CONTAINS(result.err, "  iPhoneOS27.3.sdk          skip\n");
  checkOutputs("sorted", macos, sdkNames("sorted", "MacOSX"));
  CHECK_EQ(files(macos).size(), 1u);

  const std::string some = freshDir("some");
  result = runTool({"-p", "ios,tvos", "-o", some, xip("sorted")});
  CHECK_EQ(result.status, 0);
  std::vector<std::string> sdks;

  for (const char *platform : {"iPhoneOS", "AppleTVOS"})
    sdks.push_back(sdkNames("sorted", platform)[0]);

  checkOutputs("sorted", some, sdks);
}

TEST("a platform that -p names and the Xcode does not have is an error") {
  // The made-up Xcode has no SDKs of the simulators of tvOS and visionOS.
  for (const std::vector<std::string> &platforms :
       {std::vector<std::string>{"-p", "tvos-simulator"},
        {"-p", "ios,tvos-simulator", "-p", "xros-simulator"},
        {"-p", "all,tvos-simulator"}}) {
    ut::Context context(platforms.back());
    const std::string dir = freshDir("missing");
    std::vector<std::string> args = platforms;
    args.insert(args.end(), {"-o", dir, xip("sorted")});
    const harness::Result result = runTool(args);
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, platforms[1] == "ios,tvos-simulator"
                                   ? "no SDK of tvos-simulator, "
                                     "xros-simulator found\n"
                                   : "no SDK of tvos-simulator found\n");
    CHECK_NOT_CONTAINS(result.err, "Done: ");
    CHECK(files(dir).empty());
  }

  // Neither listing nor "all" asks for a platform.
  CHECK_EQ(runTool({"--list", "-p", "tvos-simulator", xip("sorted")}).status,
           0);
  CHECK_EQ(runTool({"-p", "all", "-o", freshDir("missing-all"),
                    xip("sorted")})
               .status,
           0);

  // An SDK that is not written because its tarball exists is not missing.
  const std::string dir = freshDir("missing-exists");
  REQUIRE(runTool({"-p", "ios", "-o", dir, xip("sorted")}).status == 0);
  const harness::Result result =
      runTool({"-p", "ios,tvos", "-o", dir, xip("sorted")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "exists (use -f to overwrite it)");
  CHECK_NOT_CONTAINS(result.err, "no SDK of");
}

TEST("the same bytes with any number of threads and with a full scan") {
  const std::string base = freshDir("bytes-1");
  REQUIRE(runTool({"-p", "all", "-j", "1", "-o", base, xip("tree")}).status ==
          0);

  struct Variant {
    const char *name;
    std::vector<std::string> args;
  };
  const Variant variants[] = {
      {"j8", {"-j", "8"}},
      {"j2", {"-j", "2"}},
      {"full-scan", {"--full-scan", "-j", "5"}},
      {"full-scan-j1", {"--full-scan", "-j", "1"}},
  };

  for (const Variant &variant : variants) {
    ut::Context context(variant.name);
    const std::string dir = freshDir(std::string("bytes-") + variant.name);
    std::vector<std::string> args = variant.args;
    args.push_back("-p");
    args.push_back("all");
    args.push_back("-o");
    args.push_back(dir);
    args.push_back(xip("tree"));
    REQUIRE(runTool(args).status == 0);
    CHECK(files(dir) == files(base));

    for (const std::string &name : files(base))
      CHECK(bytesOf(dir + "/" + name) == bytesOf(base + "/" + name));
  }
}

TEST("a reproducible run gives the same bytes and fixed attributes") {
  harness::requirePython();
  const std::string first = freshDir("repro-1");
  const std::string second = freshDir("repro-2");
  const std::string third = freshDir("repro-3");
  unsetenv("SOURCE_DATE_EPOCH");
  setenv("TZ", "Asia/Tokyo", 1);
  REQUIRE(runTool({"--reproducible", "-p", "all", "-j", "1", "-o", first,
                   xip("tree")})
              .status == 0);
  setenv("TZ", "America/Los_Angeles", 1);
  REQUIRE(runTool({"--reproducible", "--full-scan", "-p", "all", "-j", "7",
                   "-o", second, xip("tree")})
              .status == 0);
  CHECK(files(first) == files(second));

  for (const std::string &name : files(first))
    CHECK(bytesOf(first + "/" + name) == bytesOf(second + "/" + name));

  // The attributes: the owner, the names, the modes and the time.
  const std::string attributes = ut::tmpDir() + "/repro.attributes";
  REQUIRE(ut::writeFile(attributes,
                        "owner=0:0\nno-names=1\nmodes=755,644\n"
                        "mtime=946684800\nmtime-all=1\n"));

  for (const std::string &sdk : sdkNames("tree")) {
    ut::Context context(sdk);
    std::string problems;
    CHECK(harness::checkTar(first + "/" + sdk + ".tar.xz",
                            expectation("tree", sdk), problems, attributes));
    CHECK_CONTAINS(problems, " 0 problems");
  }

  // With SOURCE_DATE_EPOCH: no entry is later than it.
  setenv("SOURCE_DATE_EPOCH", "1500000000", 1);
  REQUIRE(runTool({"--reproducible", "-p", "macos", "-o", third, xip("tree")})
              .status == 0);
  unsetenv("SOURCE_DATE_EPOCH");
  REQUIRE(ut::writeFile(attributes,
                        "owner=0:0\nno-names=1\nmodes=755,644\n"
                        "mtime=1500000000\nmtime-all=1\n"));
  std::string problems;
  const std::string sdk = sdkNames("tree", "MacOSX")[0];
  CHECK(harness::checkTar(third + "/" + sdk + ".tar.xz",
                          expectation("tree", sdk), problems, attributes));
  CHECK_CONTAINS(problems, " 0 problems");

  // Without the option, modes and times are those of the archive.
  const std::string plain = freshDir("plain");
  REQUIRE(runTool({"-p", "macos", "-o", plain, xip("tree")}).status == 0);
  REQUIRE(ut::writeFile(attributes, "mtime=1700000000\nmtime-all=1\n"));
  CHECK(harness::checkTar(plain + "/" + sdk + ".tar.xz",
                          expectation("tree", sdk), problems, attributes));
  CHECK_CONTAINS(problems, " 0 problems");
}

TEST("a wrong SOURCE_DATE_EPOCH is a usage error") {
  setenv("SOURCE_DATE_EPOCH", "yesterday", 1);
  Result result = runTool({"--reproducible", "-o", freshDir("sde"),
                           xip("sorted")});
  unsetenv("SOURCE_DATE_EPOCH");
  CHECK_EQ(result.status, 2);
  CHECK_CONTAINS(result.err,
                 "SOURCE_DATE_EPOCH is not a number of seconds: \"yesterday\"");
}

TEST("--list -v adds a table with the details of each SDK") {
  Result plain = runTool({"-l", xip("sorted")});
  Result verbose = runTool({"-l", "-v", xip("sorted")});
  CHECK_EQ(verbose.status, 0);
  CHECK(verbose.out.compare(0, plain.out.size(), plain.out) == 0);
  CHECK_CONTAINS(verbose.out, "size  libc++     man pages\n");
  CHECK_CONTAINS(verbose.out, "MacOSX27.3.sdk           MacOSX  ");
}

TEST("--list is an error if the listing cannot be written") {
  // Takes the text and fails when it is flushed, as a full disk does.
  struct : std::streambuf {
    int overflow(int c) override { return c; }
    int sync() override { return -1; }
  } full;
  std::ostringstream err;
  std::streambuf *oldOut = std::cout.rdbuf(&full);
  std::streambuf *oldErr = std::cerr.rdbuf(err.rdbuf());
  const int status = program::run({"--list", xip("sorted")}, false, false,
                                  nullptr);
  std::cout.rdbuf(oldOut);
  std::cerr.rdbuf(oldErr);
  std::cout.clear();
  CHECK_EQ(status, 1);
  CHECK_CONTAINS(err.str(), "cannot write the listing");
}

TEST("--list shows the SDKs and writes nothing") {
  const std::string dir = freshDir("list");
  Result result = runTool({"--list", "-o", dir, xip("sorted")});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out,
           "Xcode.app has 4 SDKs:\n"
           "  MacOSX27.3.sdk            -p macos\n"
           "  iPhoneOS27.3.sdk          -p ios\n"
           "  iPhoneSimulator27.3.sdk   -p ios-simulator\n"
           "  AppleTVOS27.3.sdk         -p tvos\n");
  CHECK(!util::pathExists(dir));

  // An Xcode without macOS can be listed.
  result = runTool({"-l", xip("no-macos")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "iPhoneOS27.3.sdk          -p ios\n");
  CHECK_NOT_CONTAINS(result.out, "macos");
}

TEST("the SHA-1 of the Content is checked, and a mismatch is an error") {
  const std::string dir = freshDir("sha");
  Result result = runTool({"-o", dir, xip("checksum-wrong")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "damaged");
  CHECK_CONTAINS(result.err, "SHA-1");
  CHECK(files(dir).empty());

  result = runTool({"-l", xip("checksum-wrong")});
  CHECK_EQ(result.status, 1);

  // A damaged byte in the chunks is found, too, if the archive has a
  // checksum and xz does not.
  Bytes data = bytesOf(xip("sorted"));
  data[data.size() / 2] ^= 0x40;
  const std::string damaged = ut::tmpDir() + "/damaged.xip";
  REQUIRE(util::writeFile(damaged, data));
  result = runTool({"-o", dir, damaged});
  CHECK_EQ(result.status, 1);
  CHECK(files(dir).empty());

  // Without a checksum in the archive, there is nothing to check.
  result = runTool({"-v", "-o", freshDir("no-sha"), xip("checksum-none")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "no SHA-1 of the Content");
}

TEST("the SHA-1 is checked with any number of threads, beside any pass") {
  for (const char *jobs : {"1", "2", "3", "4", "16"}) {
    ut::Context context(std::string("-j") + jobs);
    const std::string dir = freshDir(std::string("sha-j") + jobs);
    Result result = runTool({"-j", jobs, "-p", "all", "-o", dir,
                             xip("checksum-wrong")});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "damaged");
    CHECK(files(dir).empty());

    result = runTool({"-j", jobs, "-l", xip("checksum-wrong")});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "damaged");

    // The right one passes, and says so.
    result = runTool({"-v", "-j", jobs, "-o",
                      freshDir(std::string("ok-j") + jobs), xip("sorted")});
    CHECK_EQ(result.status, 0);
    CHECK_CONTAINS(result.err, "Checksum of the input (SHA-1): ok");
  }
}

TEST("any number of threads decodes each chunk once and writes the same "
     "tarballs") {
  std::string first;
  std::vector<std::string> names;
  size_t chunks = 0;

  for (const char *jobs : {"1", "2", "3", "16"}) {
    ut::Context context(std::string("-j") + jobs);
    const std::string dir = freshDir(std::string("same-j") + jobs);
    Result result = runTool({"-v", "-j", jobs, "-p", "all", "-o", dir,
                             xip("sorted")});
    REQUIRE(result.status == 0);
    size_t at = result.err.find("Extract pass: ");
    REQUIRE(at != std::string::npos);
    const size_t decoded = std::stoul(result.err.substr(at + 14));
    std::vector<std::string> list = files(dir);

    if (first.empty()) {
      first = dir;
      names = list;
      chunks = decoded;
      CHECK(names.size() > 1);
      continue;
    }

    CHECK_EQ(decoded, chunks);
    CHECK(list == names);

    for (const std::string &name : names) {
      std::vector<uint8_t> a, b;
      REQUIRE(util::readFile(first + "/" + name, a));
      REQUIRE(util::readFile(dir + "/" + name, b));
      CHECK(a == b);
    }
  }
}

TEST("progress with -v, and the chunks that are not decoded") {
  Result all = runTool({"-v", "--full-scan", "-o", freshDir("v1"),
                        xip("sorted")});
  Result part = runTool({"-v", "-o", freshDir("v2"), xip("sorted")});
  CHECK_EQ(all.status, 0);
  CHECK_EQ(part.status, 0);
  CHECK_CONTAINS(part.err, "Checksum of the input (SHA-1): ok");
  CHECK_CONTAINS(part.err, "Index pass:");
  CHECK_CONTAINS(part.err, "Wrote ");

  // "Extract pass: <n> of <m> chunks decoded"
  auto decoded = [](const std::string &text, size_t &n, size_t &m) {
    size_t at = text.find("Extract pass: ");
    REQUIRE(at != std::string::npos);
    n = std::stoul(text.substr(at + 14));
    m = std::stoul(text.substr(text.find(" of ", at) + 4));
  };
  size_t allDecoded, allTotal, partDecoded, partTotal;
  decoded(all.err, allDecoded, allTotal);
  decoded(part.err, partDecoded, partTotal);
  CHECK_EQ(allDecoded, allTotal);
  CHECK_EQ(partTotal, allTotal);
  CHECK(partDecoded < allDecoded);
  CHECK(partDecoded > 0);
}

TEST("the bytes that a pass reads do not include those of the checksum") {
  // The SHA-1 runs beside the passes with -j2; the bytes that each pass
  // reports must be the same as without it.
  // "<pass>: <n> chunks decoded, <bytes> read, <seconds>"
  auto readBy = [](const std::string &text, const std::string &pass,
                   std::string &bytes) {
    const size_t at = text.find(pass);
    REQUIRE(at != std::string::npos);
    const size_t end = text.find(" read, ", at);
    REQUIRE(end != std::string::npos);
    const size_t begin = text.rfind(", ", end);
    REQUIRE(begin != std::string::npos && begin > at);
    bytes = text.substr(begin + 2, end - begin - 2);
  };
  Result checked = runTool({"-v", "-j", "2", "-o", freshDir("read-sha"),
                            xip("sorted")});
  Result unchecked = runTool({"-v", "-j", "2", "--no-verify", "-o",
                              freshDir("read-nosha"), xip("sorted")});
  REQUIRE(checked.status == 0);
  REQUIRE(unchecked.status == 0);
  CHECK_CONTAINS(checked.err, "Checksum of the input (SHA-1): ok");

  for (const char *pass : {"Index pass: ", "Extract pass: "}) {
    std::string withSha, withoutSha;
    readBy(checked.err, pass, withSha);
    readBy(unchecked.err, pass, withoutSha);
    CHECK(!withSha.empty());
    CHECK_EQ(withSha, withoutSha);
  }
}

TEST("existing tarballs are only replaced with -f") {
  const std::string dir = freshDir("force");
  REQUIRE(runTool({"-o", dir, xip("sorted")}).status == 0);
  const std::string sdk = sdkNames("sorted", "MacOSX")[0];
  const std::string path = dir + "/" + sdk + ".tar.xz";
  REQUIRE(util::writeFile(path, Bytes(3, 'x')));

  Result result = runTool({"-o", dir, xip("sorted")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "exists");
  CHECK_CONTAINS(result.err, "-f");
  CHECK(bytesOf(path) == Bytes(3, 'x'));

  result = runTool({"-f", "-o", dir, xip("sorted")});
  CHECK_EQ(result.status, 0);
  std::string problems;
  CHECK(harness::checkTar(path, expectation("sorted", sdk), problems));
}

TEST("an Xcode without macOS fails by default and works for other platforms") {
  const std::string dir = freshDir("nomac");
  Result result = runTool({"-o", dir, xip("no-macos")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "no SDK of macOS");
  CHECK(files(dir).empty());

  result = runTool({"-p", "ios", "-o", dir, xip("no-macos")});
  CHECK_EQ(result.status, 0);
  checkOutputs("no-macos", dir, sdkNames("no-macos", "iPhoneOS"));
}

TEST("failed runs leave no output, and the output directory is made") {
  // The tarball of the second SDK cannot be made, because there is a
  // directory with its name: the first one is deleted again, and the
  // directory stays.
  const std::string dir = freshDir("fail");
  REQUIRE(util::makeDirectories(dir + "/" + sdkNames("sorted", "iPhoneOS")[0] +
                                ".tar.xz"));
  Result result = runTool({"-f", "-p", "macos,ios", "-o", dir, xip("sorted")});
  CHECK_EQ(result.status, 1);
  CHECK(!result.err.empty());
  CHECK(files(dir) == std::vector<std::string>(
                          1, sdkNames("sorted", "iPhoneOS")[0] + ".tar.xz"));
  CHECK(util::isDirectory(dir + "/" + sdkNames("sorted", "iPhoneOS")[0] +
                          ".tar.xz"));

  const std::string made = freshDir("made") + "/a/b";
  result = runTool({"-p", "macos", "-o", made, xip("sorted")});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(files(made).size(), 1u);
}

TEST("bad inputs") {
  const std::string dir = freshDir("bad");
  Result result = runTool({"-o", dir, ut::tmpDir() + "/missing.xip"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "missing.xip");

  // Not a XAR archive.
  const std::string text = ut::tmpDir() + "/text.xip";
  REQUIRE(util::writeFile(text, Bytes(1000, 'a')));
  result = runTool({"-o", dir, text});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "not a XAR archive");

  // A XAR archive that is not an Xcode: one of the XAR tests. Not one of
  // bsdtar, which is built without XAR on some systems.
  const std::string other = ut::dataDir() + "/xar/no-content.in";
  result = runTool({"-o", dir, other});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "no Content");

  // A directory.
  result = runTool({"-o", dir, ut::tmpDir()});
  CHECK_EQ(result.status, 1);

  // The first input that fails ends the run; usage errors come first.
  result = runTool({"-p", "bogus", xip("sorted")});
  CHECK_EQ(result.status, 2);
  CHECK_CONTAINS(result.err, "Try 'xc-sdk-gen --help'");
  CHECK(files(dir).empty());
}

TEST("damaged Xcode files are refused with a message and leave no output") {
  const struct {
    const char *name;
    const char *message;
  } bad[] = {
      {"content-encoded", "the Content of the XAR archive is encoded"},
      {"no-chunks", "the Content has no chunks"},
      {"cpio-no-end", "the cpio archive in the Content has no end"},
      {"cpio-cut", "the cpio archive in the Content has no end"},
      {"sdk-flood", "more SDK directories than this tool handles"},
      {"path-dotdot", "unsafe path in the input: "},
      {"path-dotdot-toolchain", "unsafe path in the input: usr/include/c++"},
      {"link-long-alias", "has 5000 bytes, which is too long"},
      {"link-long-inner", "has 5000 bytes, which is too long"},
      {"link-long-toolchain", "has 5000 bytes, which is too long"},
      {"content-not-pbzx", "content-not-pbzx.in: "},
      {"xar-truncated", "xar-truncated.in: "},
  };

  for (const auto &test : bad) {
    ut::Context context(test.name);

    for (unsigned jobs : {1u, 4u}) {
      const std::string dir = freshDir(std::string("bad-") + test.name);
      Result result = runTool({"-p", "all", "-j", std::to_string(jobs), "-o",
                               dir, xip(test.name)});
      CHECK_EQ(result.status, 1);
      CHECK_CONTAINS(result.err, test.message);
      CHECK(files(dir).empty());
    }
  }
}

#ifndef _WIN32
TEST("-f renames a tarball over a link and does not write through it") {
  // The link points to /dev/full, where every write fails: the tarball is
  // written under a temporary name, which then replaces the link.
  const std::string dir = freshDir("full");
  const std::string link = dir + "/MacOSX27.3.sdk.tar.gz";
  REQUIRE(mkdir(dir.c_str(), 0755) == 0);

  for (unsigned jobs : {1u, 4u}) {
    ut::Context context(std::to_string(jobs) + " jobs");
    unlink(link.c_str());
    REQUIRE(symlink("/dev/full", link.c_str()) == 0);
    Result result = runTool({"-f", "--format", "gz", "--level", "1", "-j",
                             std::to_string(jobs), "-o", dir, xip("big")});
    CHECK_EQ(result.status, 0);
    struct stat info;
    REQUIRE(lstat(link.c_str(), &info) == 0);
    CHECK(S_ISREG(info.st_mode));
    CHECK(bytesOf(link).size() > 1000000u);
    CHECK_EQ(files(dir).size(), 4u);
  }
}

TEST("a run that ends before the checksum of the input leaves no tarball "
     "under its name") {
  // The Content does not match its SHA-1. The child ends the way a kill
  // would, without any cleanup, when the tarballs are written and the
  // checksum is still to be waited for.
  for (const char *jobs : {"2", "4"}) {
    ut::Context context(std::string("-j") + jobs);
    const std::string dir = freshDir(std::string("killed-j") + jobs);
    const pid_t pid = fork();
    REQUIRE(pid >= 0);

    if (pid == 0) {
      extract::setChecksumHookForTesting([]() { _exit(9); });
      runTool({"-j", jobs, "-p", "all", "-o", dir, xip("checksum-wrong")});
      _exit(0);
    }

    int status = 0;
    REQUIRE(waitpid(pid, &status, 0) == pid);
    CHECK(WIFEXITED(status));
    CHECK_EQ(WEXITSTATUS(status), 9);

    // The tarballs are there under their temporary names only.
    const std::vector<std::string> names = files(dir);
    CHECK(!names.empty());

    for (const std::string &name : names) {
      ut::Context file(name);
      CHECK_EQ(name[0], '.');
      CHECK(name.size() > 5 && name.compare(name.size() - 5, 5, ".part") == 0);
    }
  }
}
#endif

TEST("the table and the line say how much is compressed") {
  // The fixtures are done before the usual pause between two lines, so the
  // pause is switched off.
  setenv("XC_SDK_GEN_PROGRESS_MS", "0", 1);
  // At level 0 a block is 768 KiB; the file "big" has 5 MiB that do not
  // compress.
  Result table = runTool({"--level", "0", "-p", "all", "-o",
                          freshDir("pace-table"), xip("big")}, true, true);
  Result line = runTool({"--level", "0", "-p", "all", "-o",
                         freshDir("pace-line"), xip("big")}, true, false);
  Result verbose = runTool({"-v", "--level", "0", "-p", "all", "-o",
                            freshDir("pace-v"), xip("big")}, true, true);
  unsetenv("XC_SDK_GEN_PROGRESS_MS");
  CHECK_EQ(table.status, 0);
  CHECK_EQ(line.status, 0);
  CHECK_EQ(verbose.status, 0);

  CHECK_CONTAINS(table.err, "extracting");
  CHECK_CONTAINS(table.err, "compressing ");
  CHECK(table.err.find("writing  ") == std::string::npos);
  CHECK_CONTAINS(table.err, " compressed, ");
  CHECK_CONTAINS(table.err, " running");
  CHECK_CONTAINS(line.err, " compressed, ");

  // The table has the numbers once: the "Wrote" lines come with -v only, and
  // one line names the directory.
  CHECK(table.err.find("Wrote /") == std::string::npos);
  CHECK_CONTAINS(table.err, "Wrote to ");
  CHECK_CONTAINS(verbose.err, "Wrote /");
  CHECK_CONTAINS(line.err, "Wrote /");
}

TEST("the output directory cannot be made, or is a file") {
  const std::string file = ut::tmpDir() + "/not-a-directory";
  REQUIRE(util::writeFile(file, Bytes(10, 'x')));
  Result result = runTool({"-o", file + "/sub", xip("sorted")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "cannot make the directory " + file + "/sub");
  result = runTool({"-o", file, xip("sorted")});
  CHECK_EQ(result.status, 1);
  CHECK(!result.err.empty());
}

TEST("several inputs are made one after the other") {
  const std::string dir = freshDir("several");
  Result result = runTool({"-p", "macos", "-o", dir, xip("names"),
                          xip("sorted")});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(files(dir).size(), 3u);

  // The second one has a name that exists: the first stays.
  const std::string again = freshDir("several-2");
  result = runTool({"-p", "macos", "-o", again, xip("sorted"), xip("tree")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "exists");
  CHECK_EQ(files(again).size(), 1u);
}

TEST("--help and --version") {
  Result result = runTool({"--help"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "usage: xc-sdk-gen");
  result = runTool({"--version"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "OSXCross xc-sdk-gen unknown commit (built unknown)\n");
  result = runTool({});
  CHECK_EQ(result.status, 2);
  CHECK_CONTAINS(result.err, "no input file");
}

TEST("the output says what happens, and does not change the tarballs") {
  const std::string quiet = freshDir("out-q");
  const std::string normal = freshDir("out-n");
  const std::string verbose = freshDir("out-v");
  const std::string debug = freshDir("out-vv");
  Result q = runTool({"-q", "-p", "all", "-o", quiet, xip("tree")});
  Result n = runTool({"-p", "all", "-o", normal, xip("tree")});
  Result v = runTool({"-v", "-p", "all", "-o", verbose, xip("tree")});
  Result vv = runTool({"-vv", "-p", "all", "-o", debug, xip("tree")});
  CHECK_EQ(q.status, 0);
  CHECK_EQ(n.status, 0);
  CHECK_EQ(v.status, 0);
  CHECK_EQ(vv.status, 0);

  // -q: nothing. Else one line for each stage, and no more lines of the
  // kinds of the next level. The streams are pipes, so there is no progress
  // line and no carriage return anywhere.
  CHECK_EQ(q.err, "");
  CHECK_CONTAINS(n.err, "Reading tree.in (");
  CHECK_CONTAINS(n.err, "Found 4 SDKs in Xcode.app, writing all to ");
  CHECK_CONTAINS(n.err, "  AppleTVOS27.3.sdk         write\n");
  CHECK_NOT_CONTAINS(n.err, "skip");
  // With -p all there are no warnings about the platforms that are missing.
  CHECK_NOT_CONTAINS(n.err, "Warning");
  CHECK_CONTAINS(n.err, "Checksum of the input (SHA-1): ok");
  CHECK_CONTAINS(n.err, "Done: 4 tarballs, ");
  CHECK_CONTAINS(n.err, " threads)");
  CHECK(n.err.find("Extract pass") == std::string::npos);
  CHECK(n.err.find("Index pass") == std::string::npos);
  CHECK(n.err.find("Extracting:") == std::string::npos);

  for (const std::string *text : {&n.err, &v.err, &vv.err})
    CHECK(text->find('\r') == std::string::npos);

  size_t wrote = 0;

  for (size_t at = n.err.find("Wrote "); at != std::string::npos;
       at = n.err.find("Wrote ", at + 1))
    wrote++;

  CHECK_EQ(wrote, 4u);

  // The threads and the memory are said without -v too.
  CHECK_CONTAINS(n.err, "Threads: ");
  CHECK_CONTAINS(n.err, "memory: up to ");

  // -v adds the numbers: threads and memory, the passes, what goes into each
  // SDK, the compression of each tarball.
  CHECK_CONTAINS(v.err, "Threads: ");
  CHECK_CONTAINS(v.err, "memory: up to ");
  CHECK_CONTAINS(v.err, "Index pass: ");
  CHECK_CONTAINS(v.err, "Extract pass: ");
  CHECK_CONTAINS(v.err, "chunks decoded (");
  CHECK_CONTAINS(v.err, " skipped)");
  CHECK_CONTAINS(v.err, "  SDK ");
  CHECK_CONTAINS(v.err, "  platform  ");
  CHECK_CONTAINS(v.err, "size  libc++     man pages\n");
  CHECK_CONTAINS(v.err, "MacOSX27.3.sdk           MacOSX  ");
  CHECK_CONTAINS(v.err, "  SDK        yes\n");
  CHECK_CONTAINS(v.err, "  toolchain  no\n");
  CHECK_CONTAINS(v.err, "Hard links of the SDKs: ");
  CHECK_CONTAINS(v.err, "of tar data, compressed to ");
  CHECK_CONTAINS(v.err, "Entries are in the order of a tree");
  CHECK(v.err.find("Chunk runs:") == std::string::npos);
  CHECK_CONTAINS(vv.err, "Chunk runs: ");
  CHECK(v.err.size() > n.err.size());
  CHECK(vv.err.size() > v.err.size());

  // The same bytes whatever is said.
  for (const std::string &name : files(normal)) {
    ut::Context context(name);
    CHECK(bytesOf(normal + "/" + name) == bytesOf(quiet + "/" + name));
    CHECK(bytesOf(normal + "/" + name) == bytesOf(verbose + "/" + name));
    CHECK(bytesOf(normal + "/" + name) == bytesOf(debug + "/" + name));
  }

  CHECK_EQ(files(normal).size(), 4u);
  CHECK_EQ(files(quiet), files(normal));
}

TEST("errors are printed with -q, and -q does not go with -v") {
  Result result = runTool({"-q", "-o", freshDir("q-error"), "missing.xip"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "missing.xip");

  result = runTool({"-q", "-v", xip("sorted")});
  CHECK_EQ(result.status, 2);
  CHECK_CONTAINS(result.err, "-q and -v");

  // A listing is printed with -q, and nothing else.
  result = runTool({"-q", "-l", xip("sorted")});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  CHECK(!result.out.empty());
}

TEST("a terminal gets a progress line that is rewritten and removed") {
  const std::string dir = freshDir("progress");
  Result result = runTool({"-p", "all", "-o", dir, xip("tree")}, true);
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "\r  Extracting: ");
  CHECK_CONTAINS(result.err, " chunks), ");
  CHECK_CONTAINS(result.err, "/s");

  // Every line that starts with the progress is ended by a carriage return
  // before the next text, so that no line is left on the screen: the text
  // after the last carriage return is the last line of output.
  CHECK(result.err.find("\nExtracting") == std::string::npos);
  const size_t last = result.err.rfind('\r');
  REQUIRE(last != std::string::npos);
  CHECK(result.err.find("Wrote ", last) != std::string::npos);

  // -q has no progress line either.
  result = runTool({"-q", "-p", "all", "-o", freshDir("progress-q"),
                    xip("tree")}, true);
  CHECK_EQ(result.err, "");
}

TEST("a terminal with escape sequences gets a table that is rewritten") {
  const std::string plain = freshDir("table-plain");
  const std::string live = freshDir("table-live");
  // With -j 4 the checksum of the input is finished after the tarballs.
  Result a = runTool({"-j", "4", "-p", "all", "-o", plain, xip("tree")});
  Result b = runTool({"-j", "4", "-p", "all", "-o", live, xip("tree")}, true,
                     true);
  CHECK_EQ(a.status, 0);
  CHECK_EQ(b.status, 0);

  // A pipe gets no escape sequence and no carriage return.
  CHECK(a.err.find('\x1b') == std::string::npos);
  CHECK(a.err.find('\r') == std::string::npos);
  CHECK_CONTAINS(a.err, "  MacOSX27.3.sdk            write\n");

  // The block is printed first, then the rows are rewritten: up to the first
  // row (4 rows), each line erased and written again.
  CHECK_CONTAINS(b.err, "  MacOSX27.3.sdk            write\n");
  CHECK_CONTAINS(b.err, "\r\x1b[4A\x1b[2K  MacOSX27.3.sdk            ");
  CHECK_CONTAINS(b.err, "  SDK ");
  CHECK_CONTAINS(b.err, "State           Tar data      Output  Rate\n");
  CHECK_CONTAINS(b.err, "waiting");
  CHECK_CONTAINS(b.err, "done");
  CHECK_CONTAINS(b.err, " -> ");
  CHECK_CONTAINS(b.err, "Extracting: ");

  // The end state of the table is the last thing before the next text, which
  // starts on the line of the progress. The tarballs get their names after
  // the checksum.
  const size_t checked =
      b.err.find("\x1b[2KChecksum of the input (SHA-1): ok\n");
  CHECK(checked != std::string::npos);
  CHECK(b.err.find("Wrote to " + live + "\n", checked) != std::string::npos);

  // The same tarballs.
  CHECK(files(plain) == files(live));

  for (const std::string &name : files(plain)) {
    ut::Context context(name);
    CHECK(bytesOf(plain + "/" + name) == bytesOf(live + "/" + name));
  }

  // The speed is in the lines of the tarballs, also without a terminal.
  CHECK_CONTAINS(a.err, " entries, ");
  CHECK_CONTAINS(a.err, "/s)");

  // A terminal without escape sequences has the single line only; -q neither.
  Result c = runTool({"-p", "all", "-o", freshDir("table-line"), xip("tree")},
                     true, false);
  CHECK_CONTAINS(c.err, "\r  Extracting: ");
  CHECK(c.err.find('\x1b') == std::string::npos);
  Result d = runTool({"-q", "-p", "all", "-o", freshDir("table-q"),
                      xip("tree")}, true, true);
  CHECK_EQ(d.err, "");
}

TEST("--no-verify skips the checksum of the input, and only that") {
  const std::string checked = freshDir("verify-on");
  const std::string unchecked = freshDir("verify-off");
  Result a = runTool({"-p", "all", "-o", checked, xip("tree")});
  Result b = runTool({"--no-verify", "-p", "all", "-o", unchecked,
                      xip("tree")});
  CHECK_EQ(a.status, 0);
  CHECK_EQ(b.status, 0);
  CHECK_CONTAINS(a.err, "Checksum of the input (SHA-1): ok");
  CHECK_NOT_CONTAINS(a.err, "not checked");
  CHECK_CONTAINS(b.err, "Checksum of the input: not checked (--no-verify)");
  CHECK_NOT_CONTAINS(b.err, "(SHA-1): ok");

  // The same tarballs.
  CHECK(files(checked) == files(unchecked));

  for (const std::string &name : files(checked)) {
    ut::Context context(name);
    CHECK(bytesOf(checked + "/" + name) == bytesOf(unchecked + "/" + name));
  }

  // A wrong checksum of the Content is only found when it is checked.
  Result wrong = runTool({"-o", freshDir("verify-wrong"),
                          xip("checksum-wrong")});
  CHECK_EQ(wrong.status, 1);
  CHECK_CONTAINS(wrong.err, "damaged");
  const std::string skipped = freshDir("verify-wrong-off");
  wrong = runTool({"-p", "macos", "--no-verify", "-o", skipped,
                   xip("checksum-wrong")});
  CHECK_EQ(wrong.status, 0);
  CHECK_EQ(files(skipped).size(), 1u);

  // The checksum is checked in every mode: with one thread (first, by itself),
  // with listing, and beside the passes.
  for (const char *jobs : {"1", "2", "5"}) {
    ut::Context context(std::string("-j") + jobs);
    Result r = runTool({"-j", jobs, "-o", freshDir("verify-j"),
                        xip("checksum-wrong")});
    CHECK_EQ(r.status, 1);
  }

  // The table of contents is always checked, also with --no-verify.
  for (const char *flag : {"--no-verify", "-q"}) {
    Result r = runTool({flag, "-o", freshDir("toc-wrong"),
                        xip("toc-checksum-wrong")});
    CHECK_EQ(r.status, 1);
    CHECK_CONTAINS(r.err, "checksum of the XAR table of contents");
  }

  Result list = runTool({"-l", "--no-verify", xip("toc-checksum-wrong")});
  CHECK_EQ(list.status, 1);
}

TEST("the size of the xz blocks is shown in the unit that fits") {
  Result level5 = runTool({"-v", "-o", freshDir("blocks-5"), xip("tree")});
  CHECK_CONTAINS(level5.err, "xz blocks of 24 MiB");
  // Level 0 has a dictionary of 256 KiB: blocks of 768 KiB, not 0 MiB.
  Result level0 = runTool({"-v", "--level", "0", "-o", freshDir("blocks-0"),
                           xip("tree")});
  CHECK_CONTAINS(level0.err, "xz blocks of 768 KiB");
  CHECK_NOT_CONTAINS(level0.err, "0 MiB");
}

// An archive that the built-in Apple root accepts cannot be made here;
// common/tests/formats/archive/xar-signature.cpp checks signed archives
// with a test root.
TEST("--verify-signature refuses unsigned .xip files and other inputs") {
  const std::string dir = freshDir("verify-signature");
  Result result =
      runTool({"--verify-signature", "-o", dir, xip("sorted")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "not signed: the archive has no RSA or CMS "
                             "signature");
  CHECK(harness::filesIn(dir).empty());

  result = runTool({"--verify-signature", "-l", xip("sorted")});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "");

  result = runTool({"--verify-signature", "-o", dir,
                    ut::dataDir() + "/aeaxcode/aea-sorted.in"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "invalid AEA certificate chain");
  CHECK(harness::filesIn(dir).empty());

  // Without the option the same .xip is read.
  result = runTool({"-l", xip("sorted")});
  CHECK_EQ(result.status, 0);
}
