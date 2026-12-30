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
 *  exception for OpenSSL; see stapler/COPYING.                        *
 ***********************************************************************/

#include "common/base/util/file.h"
#include "harness/fixtures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Measured with Apple's stapler of Xcode 27.3, without --ticket.
const char *const AppleUsage =
    "Usage: stapler staple [-q] [-v] path\n"
    "\tRetrieves a ticket and attaches it to the supported file\n"
    "\tformat at path.\n"
    "\n"
    "Usage: stapler validate [-q] [-v] path\n"
    "\tValidates an existing stapled ticket.\n"
    "\n"
    "Supported file formats are: UDIF disk images, code-signed executable\n"
    "bundles, and signed \"flat\" installer packages.\n";

} // unnamed namespace

TEST("a command line that is not understood gets the usage text") {
  const harness::Setup setup;
  const std::vector<std::vector<std::string>> cases = {
      {},
      {"-h"},
      {"--help"},
      {"staple"},
      {"validate"},
      {"foo", "x"},
      {"validate", "a", "b"},
      {"validate", "-x", "a"},
      {"validate", "--ticket", "t", "a"},
      {"staple", "--ticket"},
      {"staple", "--ticket", "a"},
      {"staple", "--ticket", "a", "--ticket", "b", "c"},
      {"staple", ""},
  };

  for (const std::vector<std::string> &args : cases) {
    std::string line;

    for (const std::string &arg : args)
      line += arg + " ";

    ut::Context context(line);
    const harness::Result result = setup.run(args);
    CHECK_EQ(result.status, 64);
    CHECK_EQ(result.out, "");
    CHECK_EQ(result.err, AppleUsage);
  }
}

TEST("--version names OSXCross") {
  const harness::Setup setup;
  const harness::Result result = setup.run({"--version"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "OSXCross");
  CHECK_CONTAINS(result.out, "stapler");
}

TEST("a path that does not exist") {
  const harness::Setup setup;

  for (const char *command : {"staple", "validate"}) {
    harness::Result result = setup.run({command, "/nonexistent.app"});
    CHECK_EQ(result.status, 66);
    CHECK_EQ(result.out, "File /nonexistent.app does not exist.\n");
    CHECK_EQ(result.err, "");
    result = setup.run({command, "-q", "/nonexistent.app"});
    CHECK_EQ(result.status, 66);
    CHECK_EQ(result.out + result.err, "");
    // -v wins over -q.
    result = setup.run({command, "-q", "-v", "/nonexistent.app"});
    CHECK_CONTAINS(result.out, "does not exist");
  }
}

TEST("files that are no item, and errors with -q") {
  const harness::Setup setup;
  const std::string text = ut::tmpDir() + "/a.txt";
  REQUIRE(ut::writeFile(text, "hello"));
  harness::Result result = setup.run({"validate", text});
  CHECK_EQ(result.status, 66);
  CHECK_CONTAINS(result.err, "not a supported file format");
  CHECK_EQ(setup.run({"validate", "-q", text}).err, "");

  const std::string encrypted = ut::tmpDir() + "/e.dmg";
  REQUIRE(ut::writeFile(encrypted, "encrcdsa and more"));
  result = setup.run({"validate", encrypted});
  CHECK_EQ(result.status, 66);
  CHECK_CONTAINS(result.err, "encrypted");
}

TEST("staple without --ticket says how to attach one") {
  const harness::Setup setup;
  const std::string image = harness::makeImage("a.dmg");
  const std::string before = harness::readText(image);
  const harness::Result result = setup.run({"staple", image});
  CHECK_EQ(result.status, 68);
  CHECK_CONTAINS(result.err, "--ticket <file>");
  CHECK_EQ(harness::readText(image), before);
}

TEST("a supplied ticket that cannot be used writes nothing") {
  const harness::Setup setup;
  const std::string image = harness::makeImage("a.dmg");
  const std::string before = harness::readText(image);
  util::Bytes good = setup.makeTicket(harness::entriesOfImage(image));

  // Missing, not a ticket, damaged, and under another root.
  CHECK_EQ(setup.run({"staple", "--ticket", "/nonexistent", image}).status,
           65);
  CHECK_EQ(setup.staple(image, util::Bytes(100, 1)).status, 65);
  util::Bytes damaged = good;
  damaged[damaged.size() / 2] ^= 1;
  CHECK_EQ(setup.staple(image, damaged).status, 65);
  harness::Setup other;
  other.trust.ticketRoots = {
      harness::makeTicketAuthority("other").rootDER};
  CHECK_EQ(other.staple(image, good).status, 65);
  CHECK_EQ(harness::readText(image), before);
}

TEST("the released program trusts only Apple, whatever the environment") {
  const harness::Setup setup;
  const std::string image = harness::makeImage("a.dmg");
  const ut::ScopedEnv first("OSXCROSS_TOOLS_STAPLER_TRUSTED_ROOTS",
                            setup.authority.root.c_str());
  const ut::ScopedEnv second("OSXCROSS_TOOLS_PKGUTIL_TRUSTED_ROOTS",
                             setup.authority.root.c_str());
  harness::Setup released;
  released.trust = item::getAppleTrust();
  const harness::Result result = released.staple(
      image, setup.makeTicket(harness::entriesOfImage(image)));
  CHECK_EQ(result.status, 65);
}
