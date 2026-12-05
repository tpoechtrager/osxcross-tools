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

// The command line of codesign, as getopt_long() reads it.

#include "framework/test.h"
#include "harness/program.h"

TEST("without arguments, the usage") {
  const ut::RunResult result = harness::runCodesign({});
  CHECK_EQ(result.exitCode, 2);
  CHECK_CONTAINS(result.err, "Usage: codesign -s identity");
  CHECK_EQ(harness::runCodesign({"-v"}).exitCode, 2);
}

TEST("unknown, ambiguous and incomplete options") {
  struct Case {
    std::vector<std::string> args;
    const char *message;
  };

  const Case cases[] = {
      {{"--nope", "x"}, "codesign: unrecognized option `--nope'"},
      {{"--ver", "x"}, "codesign: option `--ver' is ambiguous"},
      {{"-X", "x"}, "codesign: invalid option -- X"},
      {{"-s"}, "codesign: option requires an argument -- s"},
      {{"--identifier"}, "codesign: option `--identifier' requires an "
                         "argument"},
      {{"--force=1", "x"}, "codesign: option `--force' doesn't allow an "
                           "argument"},
      {{"-s", "-", "-d", "x"}, "only one of -s, -v, -d and "
                               "--remove-signature is possible"},
      {{"-o", "fast", "-s", "-", "x"}, "invalid flag \"fast\""},
      {{"-P", "1000", "-s", "-", "x"}, "page size must be a power of two"},
      {{"--runtime-version", "1.2.3.4", "-s", "-", "x"},
       "invalid runtime version \"1.2.3.4\""},
  };

  for (const Case &c : cases) {
    ut::Context context(c.args.front());
    const ut::RunResult result = harness::runCodesign(c.args);
    CHECK_EQ(result.exitCode, 2);
    CHECK_CONTAINS(result.err, c.message);
  }
}

TEST("options of Apple that only work on macOS are named and rejected") {
  for (const std::vector<std::string> &args :
       std::vector<std::vector<std::string>>{
           {"-h", "1"},
           {"--detached", "sig", "-s", "-", "x"},
           {"-D", "sig", "-s", "-", "x"},
           {"--check-notarization", "x"},
           {"--launch-constraint-self", "c.plist", "-s", "-", "x"},
           {"-R", "=anchor apple", "-v", "x"}}) {
    ut::Context context(args.front());
    const ut::RunResult result = harness::runCodesign(args);
    CHECK_EQ(result.exitCode, 2);
    CHECK_CONTAINS(result.err, " is not supported by this codesign");
  }
}

TEST("options without an effect are accepted") {
  const std::string path = harness::copyMachO("arm64-exe");
  const ut::RunResult result = harness::runCodesign(
      {"-s", "-", "--timestamp=none", "--generate-entitlement-der",
       "--strip-disallowed-xattrs", "--single-threaded-signing",
       "--force-library-entitlements", "--timest", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");
}

TEST("bundled short options and attached arguments") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  ut::RunResult result =
      harness::runCodesign({"-fs-", "-itool.id", "-vo", "kill", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, path + ": signed Mach-O thin (arm64) [tool.id]\n");

  result = harness::runCodesign({"-dvv", "--", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.err, "flags=0x202(adhoc,kill)");
}
