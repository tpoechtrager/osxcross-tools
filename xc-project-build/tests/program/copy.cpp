/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


// Copy Files phases.

#include <cstdint>
#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// A 64-bit executable for arm64 without sections, with a signature that
// cannot be read if 'isSigned'.
std::string makeMachO(bool isSigned) {
  std::vector<uint32_t> words = {0xfeedfacf, 0x0100000c, 0, 2, 0, 0, 0, 0};

  if (isSigned) {
    words[4] = 1;
    words[5] = 16;
    // LC_CODE_SIGNATURE with four bytes of data.
    words.insert(words.end(), {0x1d, 16, 48, 4, 0});
  }

  std::string data;

  for (uint32_t word : words) {
    for (int i = 0; i < 4; ++i)
      data += static_cast<char>(word >> (8 * i));
  }

  return data;
}

// The files that a build of the project has stripped.
std::string build(const std::vector<std::string> &settings) {
  const std::string dir = harness::copyProject("copystrip");
  REQUIRE(ut::writeFile(dir + "/unsigned", makeMachO(false)));
  REQUIRE(ut::writeFile(dir + "/signed", makeMachO(true)));
  const std::string bin = harness::makeFakeToolchain();
  std::vector<std::string> args = {"-target", "Host",
                                   "CODE_SIGNING_ALLOWED=NO"};
  args.insert(args.end(), settings.begin(), settings.end());
  const ut::RunResult r =
      harness::runProgram(args, dir, {"PATH=" + bin + ":/usr/bin:/bin"});
  CHECK_EQ(r.exitCode, 0);
  return harness::readToolLog("strip");
}

} // unnamed namespace

TEST("a Copy Files phase strips the unsigned binaries that it copies") {
  const std::string log = build({});
  CHECK_CONTAINS(log, "/sub/libtool.a\n");
  CHECK_CONTAINS(log, "/sub/unsigned\n");
  CHECK_CONTAINS(log, "/sub/Fw.framework/Versions/A/Fw\n");
  CHECK(log.find("/sub/signed") == std::string::npos);
  CHECK(log.find("data.txt") == std::string::npos);
  CHECK(log.find("/Other") == std::string::npos);
}

TEST("COPY_PHASE_STRIP=NO copies binaries as they are") {
  CHECK_EQ(build({"COPY_PHASE_STRIP=NO"}), "");
}
