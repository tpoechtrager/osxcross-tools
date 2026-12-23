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
#include <ctime>
#include <sstream>

#include "common/base/util/file.h"
#include "common/formats/compress/lzfse.h"
#include "extract/run.h"
#include "common/tests/harness/fixtures.h"
#include "common/tests/harness/python.h"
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
  return ut::dataDir() + "/aeaxcode/" + name + ".in";
}

std::string expectation(const std::string &name, const std::string &sdk) {
  return ut::dataDir() + "/aeaxcode/" + name + "." + sdk + ".expect";
}

// The names of the SDKs of "-p all".
std::vector<std::string> sdkNames(const std::string &name) {
  std::string text;
  REQUIRE(ut::readFile(ut::dataDir() + "/aeaxcode/" + name + ".plan", text));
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

const char *const Cases[] = {
    "aea-sorted",        "aea-tree",           "aea-chunk-512",
    "aea-one-chunk",     "aea-toolchain-lib",  "aea-toolchain-both",
    "aea-toolchain-none", "aea-beta-only",     "aea-beta-and-release",
    "aea-names",         "aea-unsorted"};

} // unnamed namespace

// The files are written by tests/scripts/fixtures/aeaxcode.py: the made-up
// Xcodes of the .xip tests in an Apple Archive that is sorted by path (and
// one that is not), and the expectation is that of the .xip.
TEST("an Xcode in an .aea file gives the same tarballs as the .xip") {
  for (const char *name : Cases) {
    ut::Context context(name);
    const std::string dir = freshDirectory(std::string("out-") + name);
    harness::Result result = runTool({"-p", "all", "-o", dir, input(name)});
    CHECK_EQ(result.status, 0);
    CHECK_CONTAINS(result.err, "Reading ");
    checkTarballs(name, dir);
  }
}

TEST("a hard link without data that would be extracted is an error") {
  for (const char *name : {"aea-nodata-sdk", "aea-nodata-toolchain"}) {
    for (const char *index : {"--full-index", "--full-scan"}) {
      ut::Context context(std::string(name) + " " + index);
      const std::string dir = freshDirectory(std::string("out-") + name);
      harness::Result result =
          runTool({index, "-p", "all", "-o", dir, input(name)});
      CHECK_EQ(result.status, 1);
      CHECK_CONTAINS(result.err, "is a hard link without data");
      CHECK(filesIn(dir).empty());
    }
  }

  const std::string dir = freshDirectory("out-aea-nodata-outside");
  harness::Result result =
      runTool({"-p", "all", "-o", dir, input("aea-nodata-outside")});
  CHECK_EQ(result.status, 0);
  checkTarballs("aea-nodata-outside", dir);
}

TEST("the search by path is used for sorted records and not for others") {
  harness::Result result = runTool({"-v", "-p", "all", "-o",
                                    freshDirectory("search-1"),
                                    input("aea-sorted")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "records sorted by path, searched");
  CHECK_NOT_CONTAINS(result.err, "cannot be searched");

  result = runTool({"-v", "-p", "all", "-o", freshDirectory("search-2"),
                    input("aea-unsorted")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "cannot be searched by their paths");
  CHECK_CONTAINS(result.err, "reading all segments");

  // A file with only a few segments is read as a whole.
  result = runTool({"-v", "-p", "all", "-o", freshDirectory("search-3"),
                    input("aea-one-chunk")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "too few segments");

  result = runTool({"-v", "--full-index", "-p", "all", "-o",
                    freshDirectory("search-4"), input("aea-sorted")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "Index pass (all segments)");
  CHECK_NOT_CONTAINS(result.err, "cannot be searched");
}

TEST("the sorted search decodes large LZFSE segments without checksums") {
  const std::string dir = freshDirectory("aea-lzfse");
  const harness::Result result =
      runTool({"-v", "--no-verify", "-p", "all", "-o", dir,
               input("aea-lzfse")});

  if (!compress::lzfseAvailable()) {
    CHECK(result.status != 0);
    CHECK_CONTAINS(result.err, "LZFSE=1");
    return;
  }

  REQUIRE(result.status == 0);
  checkTarballs("aea-lzfse", dir);
}

TEST("the search keeps SDKs after an inconclusive segment prefix") {
  const std::string dir = freshDirectory("aea-prefix");
  const harness::Result result =
      runTool({"-v", "--no-verify", "-p", "all", "-o", dir,
               input("aea-prefix")});
  REQUIRE(result.status == 0);
  CHECK_CONTAINS(result.err, "records sorted by path, searched");
  // The range starts at segment 8, after the invalid record.
  CHECK_CONTAINS(result.err, "9 segments read,");
  checkTarballs("aea-prefix", dir);
}

TEST("the same bytes with any index pass, scan and number of threads") {
  const std::string base = freshDirectory("aea-bytes-base");
  REQUIRE(runTool({"-p", "all", "-j", "1", "-o", base, input("aea-tree")})
              .status == 0);
  std::vector<std::vector<std::string> > variants;
  variants.push_back({"-j", "8"});
  variants.push_back({"-j", "3", "--full-index"});
  variants.push_back({"-j", "2", "--full-scan"});
  variants.push_back({"-j", "16", "--full-scan", "--full-index"});

  for (size_t v = 0; v < variants.size(); v++) {
    ut::Context context("variant " + std::to_string(v));
    const std::string dir = freshDirectory("aea-bytes-" + std::to_string(v));
    std::vector<std::string> args = {"-p", "all", "-o", dir};
    args.insert(args.end(), variants[v].begin(), variants[v].end());
    args.push_back(input("aea-tree"));
    REQUIRE(runTool(args).status == 0);

    // The times are those of the run, which may differ by a second: only
    // --reproducible gives the same bytes. Here the sets of entries are
    // compared by the expectation.
    checkTarballs("aea-tree", dir);
  }
}

TEST("a reproducible run from an .aea gives the same bytes and fixed "
     "attributes") {
  harness::requirePython();
  const std::string first = freshDirectory("aea-repro-1");
  const std::string second = freshDirectory("aea-repro-2");
  unsetenv("SOURCE_DATE_EPOCH");
  REQUIRE(runTool({"--reproducible", "-p", "all", "-j", "1", "-o", first,
                   input("aea-tree")}).status == 0);
  REQUIRE(runTool({"--reproducible", "--full-scan", "--full-index", "-p",
                   "all", "-j", "7", "-o", second, input("aea-tree")})
              .status == 0);
  CHECK(sameFiles(first, second));

  const std::string attributes = ut::tmpDir() + "/repro.attributes";
  REQUIRE(ut::writeFile(attributes,
                        "owner=0:0\nno-names=1\nmodes=755,644\n"
                        "mtime=946684800\nmtime-all=1\n"));

  for (const std::string &sdk : sdkNames("aea-tree")) {
    ut::Context context(sdk);
    std::string problems;
    CHECK(harness::checkTar(first + "/" + sdk + ".tar.xz",
                            expectation("aea-tree", sdk), problems,
                            attributes));
    CHECK_CONTAINS(problems, " 0 problems");
  }

  // With SOURCE_DATE_EPOCH: no entry is later than it.
  const std::string third = freshDirectory("aea-repro-3");
  setenv("SOURCE_DATE_EPOCH", "1500000000", 1);
  REQUIRE(runTool({"--reproducible", "-p", "macos", "-o", third,
                   input("aea-tree")}).status == 0);
  unsetenv("SOURCE_DATE_EPOCH");
  REQUIRE(ut::writeFile(attributes,
                        "owner=0:0\nno-names=1\nmodes=755,644\n"
                        "mtime=1500000000\nmtime-all=1\n"));
  const std::string sdk = sdkNames("aea-tree")[0];
  std::string problems;
  CHECK(harness::checkTar(third + "/" + sdk + ".tar.xz",
                          expectation("aea-tree", sdk), problems,
                          attributes));
  CHECK_CONTAINS(problems, " 0 problems");
}

// The Apple Archive has no times: without --reproducible all entries get the
// time of the run, which is taken once.
TEST("without --reproducible the entries get the time of the run") {
  harness::requirePython();
  const std::string dir = freshDirectory("aea-time");
  const long before = static_cast<long>(time(nullptr));
  REQUIRE(runTool({"-p", "all", "-j", "4", "-o", dir, input("aea-tree")})
              .status == 0);
  const long after = static_cast<long>(time(nullptr));
  std::vector<std::string> names = filesIn(dir);
  REQUIRE(!names.empty());

  for (const std::string &file : names) {
    ut::Context context(file);
    harness::runPython(
        "import sys, tarfile\n"
        "times = set()\n"
        "with tarfile.open(sys.argv[1], 'r|*') as tar:\n"
        "    for m in tar:\n"
        "        times.add(m.mtime)\n"
        "assert len(times) == 1, times\n"
        "t = times.pop()\n"
        "assert int(sys.argv[2]) <= t <= int(sys.argv[3]), t\n",
        {dir + "/" + file, std::to_string(before), std::to_string(after)});
  }

  // The same time in every tarball of the run.
  harness::runPython(
      "import sys, tarfile\n"
      "times = set()\n"
      "for path in sys.argv[1:]:\n"
      "    with tarfile.open(path, 'r|*') as tar:\n"
      "        for m in tar:\n"
      "            times.add(m.mtime)\n"
      "assert len(times) == 1, times\n",
      [&]() {
        std::vector<std::string> paths;
        for (const std::string &file : names)
          paths.push_back(dir + "/" + file);
        return paths;
      }());
}

TEST("--list shows the SDKs of an .aea file and writes nothing") {
  const std::string dir = freshDirectory("aea-list");
  harness::Result result = runTool({"--list", "-o", dir, input("aea-sorted")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "Xcode.app has 4 SDKs:");
  CHECK_CONTAINS(result.out, "-p macos");
  CHECK_CONTAINS(result.out, "-p ios");
  CHECK(filesIn(dir).empty());

  result = runTool({"-l", "--full-index", input("aea-sorted")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "Xcode.app has 4 SDKs:");

  result = runTool({"-l", input("aea-no-macos")});
  CHECK_EQ(result.status, 0);
  CHECK_NOT_CONTAINS(result.out, "-p macos");
}

TEST("an Xcode without macOS fails by default for an .aea file") {
  const std::string dir = freshDirectory("aea-nomac");
  harness::Result result = runTool({"-o", dir, input("aea-no-macos")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "no SDK of macOS");
  result = runTool({"-p", "ios", "-o", dir, input("aea-no-macos")});
  CHECK_EQ(result.status, 0);
}

TEST("a segment with a wrong SHA-256 is an error, also when it is not read "
     "by the second pass") {
  const std::string dir = freshDirectory("aea-damaged");
  harness::Result result = runTool({"-o", dir, input("aea-damaged")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "SHA-256");
  CHECK(filesIn(dir).empty());

  result = runTool({"-l", input("aea-damaged")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "SHA-256");

  result = runTool({"--full-index", "-o", freshDirectory("aea-damaged-2"),
                    input("aea-damaged")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "SHA-256");
}

// --no-verify sets the option; the options can also be set directly.
TEST("the SHA-256 of the segments is not checked if it is switched off") {
  for (bool full : {false, true}) {
    ut::Context context(full ? "full index" : "sorted index");
    extract::RunOptions options;
    options.platforms.push_back("MacOSX");
    options.extract.outputDir =
        freshDirectory(full ? "aea-off-1" : "aea-off-2");
    options.extract.jobs = 3;
    options.extract.verifySegments = false;
    options.extract.fullIndex = full;
    std::ostringstream out, err;
    extract::Reporter report(err, extract::NORMAL, false);
    std::string error;
    CHECK(extract::processInput(input("aea-damaged"), options, out, report,
                                error));
    CHECK_CONTAINS(err.str(), "Checksum of the input: not checked");

    // The tarball has the changed byte: not what the expectation lists.
    std::string problems;
    const std::string sdk = sdkNames("aea-damaged")[0];
    CHECK(!harness::checkTar(options.extract.outputDir + "/" + sdk +
                                 ".tar.xz",
                             expectation("aea-damaged", sdk), problems));
  }

  // With it switched on, the same input fails.
  extract::RunOptions options;
  options.platforms.push_back("MacOSX");
  options.extract.outputDir = freshDirectory("aea-on");
  std::ostringstream out, err;
  extract::Reporter report(err, extract::NORMAL, false);
  std::string error;
  CHECK(!extract::processInput(input("aea-damaged"), options, out, report,
                               error));
  CHECK_CONTAINS(error, "SHA-256");
}

TEST("--no-verify lets a damaged segment through on the command line") {
  const std::string dir = freshDirectory("aea-noverify");
  harness::Result result = runTool({"-p", "macos", "--no-verify", "-o", dir,
                                    input("aea-damaged")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "not checked (--no-verify)");
  CHECK_EQ(filesIn(dir).size(), 1u);
}

TEST("a cut .aea file and a changed header are refused") {
  Bytes data;
  REQUIRE(util::readFile(input("aea-sorted"), data));
  const std::string dir = freshDirectory("aea-bad");
  const std::string path = ut::tmpDir() + "/cut.aea";
  Bytes cut(data.begin(), data.begin() + static_cast<long>(data.size() / 2));
  REQUIRE(util::writeFile(path, cut));
  harness::Result result = runTool({"-o", dir, path});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "cut off");
  CHECK(filesIn(dir).empty());

  data[4] = 2; // profile 2: encrypted
  REQUIRE(util::writeFile(path, data));
  result = runTool({"-o", dir, path});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "profile");
}

TEST("existing tarballs are only replaced with -f for an .aea file") {
  const std::string dir = freshDirectory("aea-force");
  REQUIRE(runTool({"-o", dir, input("aea-sorted")}).status == 0);
  harness::Result result = runTool({"-o", dir, input("aea-sorted")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "-f");
  CHECK_EQ(runTool({"-f", "-o", dir, input("aea-sorted")}).status, 0);
}
