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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#include "common/base/util/text.h"
#include "common/tls/tls.h"
#include "harness/run-notarytool.h"
#include "program/options.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

using harness::runNotarytool;

TEST("commands and help") {
  harness::Result result = runNotarytool({});
  CHECK_EQ(result.status, 0);
  CHECK(util::startsWith(result.out, "usage: notarytool check "));
  CHECK_CONTAINS(result.out, "not with Apple's service");
  CHECK_EQ(runNotarytool({"--help"}).out, result.out);
  CHECK_EQ(runNotarytool({"help"}).out, result.out);

  result = runNotarytool({"help", "info"});
  CHECK_EQ(result.status, 0);
  CHECK(util::startsWith(result.out, "usage: notarytool info "));
  CHECK_CONTAINS(result.out, "not with Apple's service");
  CHECK_EQ(runNotarytool({"info", "--help"}).out, result.out);

  result = runNotarytool({"--version"});
  CHECK_EQ(result.status, 0);
  CHECK(util::startsWith(result.out, "OSXCross notarytool "));

  result = runNotarytool({"cheque", "x"});
  CHECK_EQ(result.status, 64);
  CHECK_CONTAINS(result.err, "unknown command 'cheque'\n");
  CHECK_CONTAINS(runNotarytool({"store-credentials"}).err, "needs a keychain");
}

TEST("wrong arguments of the commands that contact Apple") {
  const struct {
    std::vector<std::string> args;
    const char *error;
  } cases[] = {
      {{"info"}, "missing argument <submission-id>"},
      {{"info", "a", "b"}, "unexpected argument 'b'"},
      {{"info", "x"}, "a key of App Store Connect is needed"},
      {{"info", "x", "--key", "k", "--key-id", "I"},
       "'x' is not the identifier of a submission"},
      {{"history", "--key"}, "option '--key' needs a value"},
      {{"history", "--key="}, "option '--key' needs a value"},
      {{"history", "--key", "k"}, "a key of App Store Connect is needed"},
      {{"history", "-d", "a/b"}, "option '-d' takes the identifier"},
      {{"history", "-i", "x"}, "option '-i' takes a UUID"},
      {{"history", "-f", "xml"}, "option '-f' takes normal, json or plist"},
      {{"history", "--verbose=1"}, "option '--verbose' takes no value"},
      {{"wait", "x", "--timeout", "5x"},
       "option '--timeout' takes a number above 0 and the unit s, m or h"},
      {{"wait", "x", "--timeout", "0"}, "option '--timeout' takes a number"},
      {{"wait", "x", "--timeout", "m"}, "option '--timeout' takes a number"},
      {{"wait", "x", "--timeout", "1000000"},
       "option '--timeout' takes a number"},
      {{"info", "x", "--timeout", "5"}, "unknown option '--timeout'"},
      {{"submit"}, "missing argument <file>"},
      {{"submit", "x", "--webhook", "ftp://a"},
       "option '--webhook' takes an http or https address"},
      {{"history", "--json"}, "unknown option '--json'"},
      {{"history", "-p", "x"}, "option '-p' is not supported. Use a key"},
  };

  for (const auto &test : cases) {
    ut::Context context(test.error);
    const harness::Result result = runNotarytool(test.args);
    CHECK_EQ(result.status, 64);
    CHECK_EQ(result.out, "");
    CHECK_CONTAINS(result.err, "notarytool: " + std::string(test.error));
  }
}

TEST("long timeouts") {
  program::Options options;
  std::string error;
  REQUIRE(program::parseOptions({"wait", "x", "--timeout", "999999h"}, options,
                                error));
  CHECK_EQ(options.timeoutSeconds, INT64_C(3599996400));
}

TEST("secrets on the command line are not repeated") {
  for (const char *option :
       {"--key", "--key-id", "--issuer", "--password", "--apple-id",
        "--unknown", "--webhook"}) {
    ut::Context context(option);
    const std::string secret = "-----BEGIN PRIVATE KEY-----MIGHAgEA";
    harness::Result result = runNotarytool({"history", option, secret});
    CHECK_EQ(result.status, 64);
    CHECK_NOT_CONTAINS(result.err, "MIGHAgEA");
    result = runNotarytool({"history", std::string(option) + "=" + secret});
    CHECK_EQ(result.status, 64);
    CHECK_NOT_CONTAINS(result.err, "MIGHAgEA");
  }
}

TEST("the variables of the login are checked as the options") {
  const char *const keyFile = "OSXCROSS_TOOLS_NOTARYTOOL_KEY_FILE";
  // What the .p8 file of a key has between its first and its last line.
  const std::string body =
      "MIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQgAAECAwQFBgcICQoLDA0O"
      "DxAREhMUFRYXGBkaGxwdHh+hRANCAAR6WTVW1qDB0QqXsYdM8nm8k2EUkqQnzB1tXH0W"
      "0u6y2bUQ0uWwG5rq3m0dO8r6Vx0r1mZt9qS2m3Hq0n1h";
  const std::string file =
      "-----BEGIN PRIVATE KEY-----\n" + body + "\n-----END PRIVATE KEY-----\n";
  const struct {
    const char *name;
    std::string value;
    const char *error;
  } cases[] = {
      {keyFile, file, "takes the path of the key file, not the key itself"},
      {keyFile, util::encodeBase64(file), "takes the path of the key file"},
      {keyFile, body, "takes the path of the key file"},
      {"OSXCROSS_TOOLS_NOTARYTOOL_KEY_ID", file,
       "takes the identifier of the key"},
      {"OSXCROSS_TOOLS_NOTARYTOOL_ISSUER", file, "takes a UUID"},
  };
  const ut::ScopedEnv key(keyFile, "/missing/AuthKey.p8");
  const ut::ScopedEnv keyID("OSXCROSS_TOOLS_NOTARYTOOL_KEY_ID", "2X9R4HXF34");

  for (const auto &test : cases) {
    ut::Context context(std::string(test.name) + ": " + test.error);
    const ut::ScopedEnv variable(test.name, test.value.c_str());
    const harness::Result result = runNotarytool({"history", "--verbose"});
    CHECK_EQ(result.status, 64);
    CHECK_CONTAINS(result.err, "notarytool: " + std::string(test.name) + " " +
                                   test.error);
    CHECK_NOT_CONTAINS(result.err, test.value.substr(0, 20));
    CHECK_NOT_CONTAINS(result.err, "MIGHAgEA");
  }
}

TEST("output that cannot be written is an error") {
  if (!ut::pathExists("/dev/full"))
    SKIP("no /dev/full");

  const ut::RunResult result = ut::runProcess(
      {"/bin/sh", "-c", std::string(UT_NOTARYTOOL) + " --help >/dev/full"},
      {"PATH=/usr/bin:/bin"});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, "notarytool: cannot write the output\n");
}

TEST("a program without TLS says so") {
  if (!tls::getBackends().empty())
    SKIP("built with TLS");

  const harness::Result result =
      runNotarytool({"history", "--key", "k", "--key-id", "I"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "notarytool: https is not possible: ");
}
