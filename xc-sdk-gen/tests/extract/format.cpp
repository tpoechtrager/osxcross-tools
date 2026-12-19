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
#include "extract/threads.h"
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

struct Input {
  const char *directory; // in the test data
  const char *name;
};

const Input Inputs[] = {{"xip", "tree"}, {"dmg", "dmg-tree"},
                        {"aeaxcode", "aea-tree"}};

std::string path(const Input &input) {
  return ut::dataDir() + "/" + input.directory + "/" + input.name + ".in";
}

std::string expectation(const Input &input, const std::string &sdk) {
  return ut::dataDir() + "/" + input.directory + "/" + input.name + "." + sdk +
         ".expect";
}

std::vector<std::string> sdkNames(const Input &input) {
  std::string text;
  REQUIRE(ut::readFile(ut::dataDir() + "/" + input.directory + "/" +
                           input.name + ".plan", text));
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

} // unnamed namespace

TEST("--format gz writes .tar.gz files with the content of the xz tarballs") {
  for (const Input &input : Inputs) {
    ut::Context context(input.name);
    const std::string dir = freshDirectory(std::string("gz-") + input.name);
    harness::Result result = runTool({"--format", "gz", "-p", "all", "-o", dir,
                                      path(input)});
    CHECK_EQ(result.status, 0);
    std::vector<std::string> want;

    for (const std::string &sdk : sdkNames(input))
      want.push_back(sdk + ".tar.gz");

    std::sort(want.begin(), want.end());
    CHECK(filesIn(dir) == want);

    for (const std::string &sdk : sdkNames(input)) {
      ut::Context row(sdk);
      std::string problems;
      CHECK(harness::checkTar(dir + "/" + sdk + ".tar.gz",
                              expectation(input, sdk), problems));
      CHECK_CONTAINS(problems, " 0 problems");
    }
  }
}

TEST("the gzip tarballs are read by gzip, tar and Python as one stream") {
  harness::requirePython();
  const std::string dir = freshDirectory("gz-tools");
  REQUIRE(runTool({"--format", "gz", "--level", "3", "-p", "all", "-o", dir,
                   path(Inputs[2])}).status == 0);

  for (const std::string &file : filesIn(dir)) {
    ut::Context context(file);
    const std::vector<std::string> env = {"PATH=/usr/bin:/bin"};
    ut::RunResult result =
        ut::runProcess({"gzip", "-t", dir + "/" + file}, env);

    if (result.exitCode == 127 || result.exitCode == -1)
      continue;

    CHECK_EQ(result.exitCode, 0);
    result = ut::runProcess({"tar", "-tzf", dir + "/" + file}, env);
    CHECK_EQ(result.exitCode, 0);
    CHECK(!result.out.empty());
    harness::runPython(
        "import gzip, sys\n"
        "data = gzip.decompress(open(sys.argv[1], 'rb').read())\n"
        "assert data[-1024:] == bytes(1024)\n",
        {dir + "/" + file});
  }
}

TEST("the gzip tarballs do not depend on the number of threads or the scan") {
  for (const Input &input : Inputs) {
    ut::Context context(input.name);
    const std::string base = freshDirectory(std::string("gz-j1-") + input.name);
    REQUIRE(runTool({"--format", "gz", "--reproducible", "-p", "all", "-j",
                     "1", "-o", base, path(input)}).status == 0);

    for (const char *jobs : {"2", "8", "16"}) {
      ut::Context row(std::string("-j") + jobs);
      const std::string dir = freshDirectory(std::string("gz-j-") + jobs +
                                             input.name);
      REQUIRE(runTool({"--format", "gz", "--reproducible", "--full-scan",
                       "-p", "all", "-j", jobs, "-o", dir, path(input)})
                  .status == 0);
      CHECK(sameFiles(base, dir));
    }
  }
}

TEST("every level of gz makes valid tarballs, and levels differ in size") {
  std::vector<uint64_t> sizes;

  for (int level : {1, 6, 12}) {
    ut::Context context("level " + std::to_string(level));
    const std::string dir = freshDirectory("gz-level-" + std::to_string(level));
    REQUIRE(runTool({"--format", "gz", "--level", std::to_string(level),
                     "-p", "macos", "-o", dir, path(Inputs[0])}).status == 0);
    std::string problems;
    const std::string sdk = sdkNames(Inputs[0])[0];
    CHECK(harness::checkTar(dir + "/" + sdk + ".tar.gz",
                            expectation(Inputs[0], sdk), problems));
    Bytes data;
    REQUIRE(util::readFile(dir + "/" + sdk + ".tar.gz", data));
    sizes.push_back(data.size());
  }

  CHECK(sizes[0] >= sizes[1]);
  CHECK(sizes[1] >= sizes[2]);
}

TEST("the existing check of names applies to .tar.gz as to .tar.xz") {
  const std::string dir = freshDirectory("gz-force");
  REQUIRE(runTool({"-p", "macos", "--format", "gz", "-o", dir,
                   path(Inputs[0])}).status == 0);
  harness::Result result = runTool({"-p", "macos", "--format", "gz", "-o", dir,
                                    path(Inputs[0])});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, ".tar.gz exists");

  // The xz tarball is another file.
  CHECK_EQ(runTool({"-p", "macos", "-o", dir, path(Inputs[0])}).status, 0);
  CHECK_EQ(filesIn(dir).size(), 2u);
}

TEST("--list does not depend on the format, and shows the names") {
  harness::Result xz = runTool({"--list", path(Inputs[0])});
  harness::Result gz = runTool({"--list", "--format", "gz", path(Inputs[0])});
  CHECK_EQ(gz.status, 0);
  CHECK_EQ(xz.out, gz.out);
}

// The numbers are the peak RSS of Xcode 27.3 from an .aea with all nine
// platforms and level 6 (REPORT-AEA-STEP3.md): the estimate must not be
// below them, and not far above.
TEST("the memory estimate covers gzip output") {
  const struct {
    unsigned threads;
    uint64_t measuredMiB;
  } rows[] = {{1, 155}, {4, 234}, {8, 452}, {16, 825}};

  for (const auto &row : rows) {
    ut::Context context("-j" + std::to_string(row.threads));
    const uint64_t estimate =
        extract::estimateMemory(row.threads, 9, 6, extract::FORMAT_GZ);
    CHECK(estimate >= row.measuredMiB << 20);
    CHECK(estimate < (row.measuredMiB << 20) * 2);
    CHECK(estimate < extract::estimateMemory(row.threads, 9, 5));
  }

  // With the memory of the xz estimate at 8 threads, gz fits more threads.
  const uint64_t available =
      extract::estimateMemory(8, 9, 5) / 80 * 100 + (1u << 20);
  CHECK_EQ(extract::chooseThreads(32, available, 9, 5).threads, 8u);
  CHECK(extract::chooseThreads(32, available, 9, 6, extract::FORMAT_GZ)
            .threads > 8);
}
