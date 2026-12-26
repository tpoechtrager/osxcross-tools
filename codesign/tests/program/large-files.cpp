/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

// Files of 3 GB are signed, checked and shown with a small part of that
// memory. The files are sparse.

#include <sys/resource.h>

#include <unistd.h>

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"
#include "harness/bundles.h"
#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

constexpr off_t LargeSize = off_t(3) << 30;

// Far below LargeSize and above what codesign needs with sanitizers.
constexpr long MaximumPeakMegaBytes = 600;

// The largest resident memory of a program that this test has run.
long getPeakMegaBytes() {
  struct rusage usage;
  REQUIRE(!getrusage(RUSAGE_CHILDREN, &usage));
#ifdef __APPLE__
  return usage.ru_maxrss >> 20;
#else
  return usage.ru_maxrss >> 10;
#endif
}

void run(const std::vector<std::string> &args) {
  const ut::RunResult result = harness::runCodesign(args);
  CHECK_EQ(result.exitCode, 0);
  CHECK(getPeakMegaBytes() < MaximumPeakMegaBytes);
}

} // unnamed namespace

TEST("a large resource is not loaded into memory") {
  const std::string app = ut::tmpDir() + "/Large.app";
  const std::string large = app + "/Contents/Resources/large";
  REQUIRE(ut::writeFile(large, ""));
  REQUIRE(!truncate(large.c_str(), LargeSize));
  harness::writeInfoPlist(app + "/Contents/Info.plist", "org.example.large",
                          "");

  run({"-s", "-", app});
  run({"-v", app});

  std::string data;
  plist::Value resources;
  REQUIRE(ut::readFile(app + "/Contents/_CodeSignature/CodeResources", data));
  REQUIRE(plist::parse(data, resources));

  // SHA-1 and SHA-256 of 3 GB of zeros from Python's hashlib.
  CHECK_EQ(util::toHex(util::toBytes(
               resources["files"]["Resources/large"].string)),
           "6e7f6dca8def40df0b21f58e11c1a41c3e000285");
  CHECK_EQ(util::toHex(util::toBytes(
               resources["files2"]["Resources/large"]["hash2"].string)),
           "305b66a59d15b252092fbda9d0971123"
           "0c429f351897cbd430e7b55a35fd3b97");
}
