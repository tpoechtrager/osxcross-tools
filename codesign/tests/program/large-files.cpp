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
#include <sys/types.h>

#include <unistd.h>

#include <cstdio>

#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"
#include "common/codesign/signature/embedded.h"
#include "harness/bundles.h"
#include "harness/encrypted-image.h"
#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

constexpr off_t LargeSize = off_t(3) << 30;

// Far below LargeSize and above what codesign needs with sanitizers.
constexpr long MaximumPeakMegaBytes = 600;

// Signing 3 GB takes about a minute on an M1 in a build with sanitizers.
constexpr double LargeTimeoutSeconds = 60 * ut::DefaultTimeoutSeconds;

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
  const ut::RunResult result =
      harness::runCodesign(args, {}, "", LargeTimeoutSeconds);
  CHECK_EQ(result.exitCode, 0);
  CHECK(getPeakMegaBytes() < MaximumPeakMegaBytes);
}

} // unnamed namespace

TEST("a large disk image is not loaded into memory") {
  const std::string path = ut::tmpDir() + "/large.dmg";
  // The trailer of UDIF at the end of 3 GB of zeros: "koly", version 4 and
  // the size of the trailer.
  util::Bytes trailer(512, 0);
  util::writeBE32(trailer.data(), 0x6b6f6c79);
  util::writeBE32(trailer.data() + 4, 4);
  util::writeBE32(trailer.data() + 8, 512);
  REQUIRE(ut::writeFile(path, ""));
  REQUIRE(!truncate(path.c_str(), LargeSize));
  FILE *file = fopen(path.c_str(), "ab");
  REQUIRE(file);
  REQUIRE(fwrite(trailer.data(), 1, trailer.size(), file) == trailer.size());
  REQUIRE(!fclose(file));

  run({"-s", "-", path});
  run({"-v", path});
  run({"-dvvv", path});
  run({"-f", "-s", "-", "-i", "other", path});
  run({"-v", path});

  // The signature starts where the data ends.
  platform::FileReader reader;
  REQUIRE(reader.open(path));
  util::Bytes rest(static_cast<size_t>(reader.getSize() - LargeSize));
  size_t count;
  REQUIRE(reader.read(LargeSize, rest.data(), rest.size(), count));
  signature::EmbeddedSignature embedded;
  std::string error;
  REQUIRE(signature::parseEmbeddedSignature(
      rest.data(), rest.size() - trailer.size(), embedded, error));
  // SHA-256 of 3 GB of zeros from Python's hashlib.
  CHECK_EQ(util::toHex(embedded.getPrimary().codeSlots.at(0)),
           "305b66a59d15b252092fbda9d0971123"
           "0c429f351897cbd430e7b55a35fd3b97");
}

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

TEST("a large encrypted disk image is not loaded into memory") {
  const std::string path = ut::tmpDir() + "/large.dmg";
  REQUIRE(ut::writeFile(
      path, util::toString(harness::makeEncryptedImage(0, 122368))));
  REQUIRE(!truncate(path.c_str(), LargeSize));

  run({"-s", "-", path});
  run({"-v", path});
  run({"-dvvv", path});
  run({"-f", "-s", "-", "-i", "other", path});
  run({"--remove-signature", path});
}
