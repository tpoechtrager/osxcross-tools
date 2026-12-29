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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#include "program/options.h"

#include <cstdlib>

#include "harness/run.h"
#include "test-framework/test.h"

namespace {

// The policy as "rsrc extattr quarantine acl reduced".
std::string policyOf(std::vector<std::string> args, bool noRsrc) {
  args.push_back("a");
  args.push_back("b");
  program::Options options;
  std::string error;
  REQUIRE(program::parseOptions(args, noRsrc, options, error) ==
          program::PARSED);
  const copy::Policy &policy = options.policy;
  std::string result;

  for (bool value : {policy.rsrc, policy.extattr, policy.quarantine,
                     policy.acl, policy.reduced})
    result += value ? '1' : '0';

  return result;
}

std::string usage(const std::string &message) {
  return "ditto: " + message + "\n" + program::getUsage();
}

} // unnamed namespace

TEST("the attribute options and DITTONORSRC") {
  CHECK_EQ(policyOf({}, false), "11110");
  CHECK_EQ(policyOf({"--norsrc"}, false), "00001");
  CHECK_EQ(policyOf({"--norsrc", "--rsrc"}, false), "11110");
  CHECK_EQ(policyOf({"--rsrc", "--norsrc"}, false), "11110");
  CHECK_EQ(policyOf({"--norsrc", "--extattr"}, false), "01001");
  CHECK_EQ(policyOf({}, true), "00001");
  CHECK_EQ(policyOf({"--rsrc"}, true), "10001");
  CHECK_EQ(policyOf({"--noextattr", "--noqtn", "--noacl"}, false), "10000");
}

TEST("errors of the command line") {
  harness::Sandbox sandbox;
  harness::fail({}, program::getUsage());
  harness::fail({"-h"}, program::getUsage());
  harness::fail({"--help", "a", "b"}, program::getUsage());
  harness::fail({"a"}, usage("No destination"));
  harness::fail({"--frob", "a", "b"}, usage("unrecognized option `--frob'"));
  harness::fail({"-z9", "a", "b"}, usage("invalid option -- 9"));
  harness::fail({"-norsrc", "a", "b"}, usage("invalid option -- n"));
  harness::fail({"-k", "a", "b"}, usage("-k requires -x or -c"));
  harness::fail({"-z", "a", "b"}, usage("-z requires -x or -c"));
  harness::fail({"-j", "a", "b"}, usage("-j requires -x or -c"));
  harness::fail({"-ckz", "a", "b"}, usage("-z is only for cpio archives"));
  harness::fail({"-c", "a", "b", "o"},
                usage("Can't archive multiple sources"));
  harness::fail({"--keepParent", "a", "b"},
                usage("--keepParent only works with -c"));
  harness::fail({"--sequesterRsrc", "a", "b"},
                usage("--sequesterRsrc is only for PKZip archives"));
  harness::fail({"--arch"}, usage("option `--arch' requires an argument"));
  harness::fail({"-ck", "--zlibCompressionLevel", "x", "a", "b"},
                "ditto: Invalid zlib compression level argument: x\n");
  harness::fail({"-ck", "--zlibCompressionLevel=12", "a", "b"},
                "ditto: Invalid zlib compression level: 12\n");
  harness::fail({"--nonAtomicCopies", "a", "b"},
                "ditto: --nonAtomicCopies is not supported\n");
  harness::fail({"--password", "a", "b"},
                "ditto: --password is not supported\n");
}
