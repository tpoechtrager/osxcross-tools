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

#include <sys/stat.h>
#include <unistd.h>

#include <functional>

#include "common/base/util/text.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "harness/signed-code.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace {

// Writes entitlements with this content of the dictionary and returns the
// path.
std::string writeEntitlements(const std::string &dict) {
  const std::string path = ut::tmpDir() + "/entitlements.plist";
  REQUIRE(ut::writeFile(
      path, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
            "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
            "<plist version=\"1.0\">\n<dict>" +
                dict + "</dict>\n</plist>\n"));
  return path;
}

const char *const GetTaskAllow = "<key>com.apple.security.get-task-allow</key>";

} // unnamed namespace

TEST("a program that is ready for distribution") {
  const harness::SignedCode code;
  const std::string path = harness::copyProgram("universal", "tool");
  code.sign(path);
  const harness::Result result = code.run({"check", path});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.out,
           "Checked 1 Mach-O file and 0 bundles: 0 errors, 0 warnings, 0 not "
           "checked.\n"
           "No known problem found. Only Apple's notary service can tell "
           "whether it accepts the software.\n");
}

TEST("one defect at a time") {
  const harness::SignedCode code;
  harness::makeAppleTSA("other", "apple-pki/devidca");
  const std::string pem = code.pki + "/developer-id-identity.pem";
  const struct {
    const char *expected;
    std::function<void(const std::string &)> prepare;
  } cases[] = {
      {"unsigned x86_64 arm64\n", [](const std::string &) {}},
      {"ad-hoc x86_64 arm64\n",
       [&](const std::string &path) { code.signPlain(path, "-", {}); }},
      // One finding, although the runtime and the timestamp are missing, too.
      {"ad-hoc x86_64 arm64\n",
       [&](const std::string &path) {
         code.signPlain(path, "-", {"--options", "runtime"});
       }},
      {"wrong-certificate x86_64 arm64\n",
       [&](const std::string &path) { code.sign(path, "development"); }},
      {"wrong-certificate x86_64 arm64\n",
       [&](const std::string &path) { code.sign(path, "distribution"); }},
      {"no-timestamp x86_64 arm64\n",
       [&](const std::string &path) {
         code.signPlain(path, pem,
                        {"--options", "runtime", "--timestamp=none"});
       }},
      {"no-hardened-runtime x86_64 arm64\n",
       [&](const std::string &path) {
         code.signPlain(path, pem, {"--timestamp=" + code.getURL()});
       }},
      {"get-task-allow x86_64 arm64\n",
       [&](const std::string &path) {
         code.sign(path, "developer-id",
                   {"--entitlements",
                    writeEntitlements(GetTaskAllow + std::string("<true/>"))});
       }},
      {"get-task-allow x86_64 arm64\n",
       [&](const std::string &path) {
         code.sign(
             path, "developer-id",
             {"--entitlements",
              writeEntitlements(GetTaskAllow +
                                std::string("<string>YES</string>"))});
       }},
      {"",
       [&](const std::string &path) {
         code.sign(path, "developer-id",
                   {"--entitlements", writeEntitlements(
                                          GetTaskAllow +
                                          std::string("<false/>"))});
       }},
      {"get-task-allow-plugins x86_64 arm64\n",
       [&](const std::string &path) {
         code.sign(path, "developer-id",
                   {"--entitlements",
                    writeEntitlements(
                        GetTaskAllow +
                        std::string("<true/><key>com.apple.security.cs."
                                    "disable-library-validation</key>"
                                    "<true/>"))});
       }},
      // codesign also writes the DER form, which is right.
      {"entitlements-format x86_64 arm64\n",
       [&](const std::string &path) {
         code.sign(path, "developer-id",
                   {"--entitlements",
                    writeEntitlements(
                        "<key>a</key><string>\xc3\xa9</string>")});
       }},
      {"old-sdk x86_64 arm64\n",
       [&](const std::string &path) {
         harness::setSDK(path, 0x000a0800);
         code.sign(path);
       }},
      {"",
       [&](const std::string &path) {
         harness::setSDK(path, 0x000a0900);
         code.sign(path);
       }},
      {"invalid-signature arm64\n",
       [&](const std::string &path) {
         code.sign(path);
         harness::damage(path);
       }},
      // Data after the last architecture belongs to no signature.
      {"invalid-signature\n",
       [&](const std::string &path) {
         code.sign(path);
         std::string data;
         REQUIRE(ut::readFile(path, data));
         REQUIRE(ut::writeFile(path, data + "x", 0755));
       }},
  };

  for (const auto &entry : cases) {
    ut::Context context(entry.expected);
    const std::string path = harness::copyProgram("universal", "tool");
    entry.prepare(path);
    CHECK_EQ(code.check(path), entry.expected);
  }
}

TEST("a timestamp of another service") {
  const harness::SignedCode code;
  const std::string tsa = harness::makeTestTSA("other");
  harness::TestTSAServer server(tsa, "reply");
  const std::string path = harness::copyProgram("arm64-exe", "tool");
  code.signPlain(path, code.pki + "/developer-id-identity.pem",
                 {"--options", "runtime", "--timestamp=" + server.getURL()});
  CHECK_EQ(code.check(path), "timestamp-authority arm64\n");
}

TEST("certificates that only look like those of Apple") {
  // The same extensions under another root.
  const harness::SignedCode code;
  const harness::TestPKI other = harness::makeTestPKI();
  const std::string path = harness::copyProgram("arm64-exe", "tool");
  code.signPlain(path, other.identityPEM,
                 {"--options", "runtime", "--timestamp=" + code.getURL()});
  CHECK_EQ(code.check(path), "wrong-certificate arm64\n");
}

TEST("an expired certificate needs a timestamp") {
  const harness::SignedCode code;

  if (harness::runOpenSSL({"req", "-help"}).err.find("-not_before") ==
      std::string::npos)
    SKIP("openssl req has no -not_before");

  // The certificate is valid for some seconds, long enough for signing.
  const std::string d = code.pki + "/";
  const time_t end = time(nullptr) + 5;
  char notAfter[32];
  struct tm parts;
  REQUIRE(gmtime_r(&end, &parts));
  strftime(notAfter, sizeof(notAfter), "%Y%m%d%H%M%SZ", &parts);
  harness::runOpenSSL({"req", "-new", "-key", d + "developer-id.key", "-out",
                       d + "short.csr", "-subj",
                       "/CN=Developer ID Application: Short (TEAM123456)"
                       "/OU=TEAM123456/O=Test/C=US"});
  harness::runOpenSSL({"x509", "-req", "-in", d + "short.csr", "-CA",
                       d + "devidca.pem", "-CAkey", d + "devidca.key",
                       "-set_serial", "99", "-not_before", "20200101000000Z",
                       "-not_after", notAfter, "-extfile", d + "ext.cnf",
                       "-extensions", "devid", "-out", d + "short.pem"});
  std::string identity;

  for (const char *name : {"developer-id.key", "short.pem", "devidca.pem",
                           "root.pem"}) {
    std::string content;
    REQUIRE(ut::readFile(d + name, content));
    identity += content;
  }

  REQUIRE(ut::writeFile(d + "short-identity.pem", identity));
  const std::string stamped = harness::copyProgram("arm64-exe", "stamped");
  const std::string expires = harness::copyProgram("arm64-exe", "expires");
  code.sign(stamped, "short");
  code.signPlain(expires, d + "short-identity.pem",
                 {"--options", "runtime,expires", "--timestamp=none"});

  while (time(nullptr) <= end)
    usleep(100000);

  CHECK_EQ(code.check(stamped), "");
  CHECK_EQ(code.check(expires), "certificate-expired arm64\n");
}

TEST("several defects at once, and other ones for each architecture") {
  const harness::SignedCode code;
  const std::string path = harness::copyProgram("universal", "tool");
  harness::setSDK(path, 0x000a0600);
  code.signPlain(
      path, code.pki + "/development-identity.pem",
      {"--timestamp=none", "--entitlements",
       writeEntitlements(GetTaskAllow + std::string("<true/>"))});
  CHECK_EQ(code.check(path), "get-task-allow x86_64 arm64\n"
                             "no-hardened-runtime x86_64 arm64\n"
                             "no-timestamp x86_64 arm64\n"
                             "old-sdk x86_64 arm64\n"
                             "wrong-certificate x86_64 arm64\n");

  const std::string intel = harness::copyProgram("x86_64-exe", "intel");
  const std::string arm = harness::copyProgram("arm64-exe", "arm");
  const std::string both = ut::tmpDir() + "/both";
  harness::setSDK(intel, 0x000a0600);
  code.sign(intel);
  code.signPlain(arm, code.pki + "/developer-id-identity.pem",
                 {"--timestamp=none"});
  harness::makeUniversal(both, {intel, arm});
  CHECK_EQ(code.check(both), "no-hardened-runtime arm64\n"
                             "no-timestamp arm64\n"
                             "old-sdk x86_64\n");

  code.sign(arm, "", {});
  harness::makeUniversal(both, {intel, arm});
  CHECK_EQ(code.check(both), "ad-hoc arm64\n"
                             "old-sdk x86_64\n");
}

TEST("the hardened runtime is for programs") {
  const harness::SignedCode code;
  const std::string pem = code.pki + "/developer-id-identity.pem";
  const std::vector<std::string> options = {"--timestamp=" + code.getURL()};

  for (const char *fixture : {"arm64-dylib", "arm64-bundle", "arm64-ios"}) {
    ut::Context context(fixture);
    const std::string path = harness::copyProgram(fixture, "tool");
    code.signPlain(path, pem, options);
    CHECK_EQ(code.check(path), "");
  }

  const std::string path = harness::copyProgram("arm64-maccatalyst", "tool");
  code.signPlain(path, pem, options);
  CHECK_EQ(code.check(path), "no-hardened-runtime arm64\n");

  // Nothing is known about programs of other platforms.
  const std::string driver = harness::copyProgram("arm64-driverkit", "dext");
  code.signPlain(driver, pem, options);
  const harness::Result result = code.run({"check", driver});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "not checked: whether this kind of file needs "
                             "the hardened runtime [runtime]\n");
}

TEST("a program without a version of the SDK") {
  const harness::SignedCode code;
  const std::string path = harness::copyProgram("ppc-noversion", "tool");
  code.sign(path);
  const harness::Result result = code.run({"check", path});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "not in the file [unknown-sdk]\n");
}

TEST("an app with nested code") {
  const harness::SignedCode code;
  const std::string app = harness::makeApp();
  CHECK_EQ(code.check(app),
           "unsigned Contents/Frameworks/Lib.framework/Versions/A/Lib arm64\n"
           "unsigned Contents/MacOS/App arm64\n"
           "unsigned Contents/MacOS/helper x86_64 arm64\n"
           "unsigned Contents/PlugIns/Plugin.bundle/Contents/MacOS/Plugin "
           "arm64\n");

  code.sign(app, "developer-id", {"--deep"});
  CHECK_EQ(code.check(app), "");
  CHECK_EQ(code.check(app + "/Contents/MacOS/App"), "");
  CHECK_EQ(code.check(ut::tmpDir() + "/App.app/Contents/Frameworks"), "");

  // The path is shown as it was given.
  const std::string link = ut::tmpDir() + "/link";
  REQUIRE(ut::makeSymlink("App.app", link));
  REQUIRE(ut::writeFile(app + "/Contents/Resources/b.txt", "new"));
  const harness::Result result = code.run({"check", link});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out,
                 "error: the bundle does not match its signature "
                 "[broken-seal]\n"
                 "  " + link + "\n"
                 "    file added: " + link + "/Contents/Resources/b.txt\n");
}

TEST("everything that is wrong with an app is named") {
  const harness::SignedCode code;
  const std::string app = harness::makeApp();
  const std::string contents = app + "/Contents";
  code.sign(app, "developer-id", {"--deep"});
  harness::damage(contents + "/MacOS/helper");
  REQUIRE(ut::writeFile(contents + "/Resources/a.txt", "changed"));
  REQUIRE(ut::writeFile(contents + "/Frameworks/Lib.framework/Versions/A/"
                                   "Resources/new.txt",
                        "new"));
  REQUIRE(ut::writeFile(contents + "/PlugIns/Plugin.bundle/Contents/"
                                   "Info.plist",
                        "<plist version=\"1.0\"><dict><key>CFBundleExecutable"
                        "</key><string>Plugin</string></dict></plist>"));
  CHECK_EQ(code.check(app),
           "broken-seal\n"
           "broken-seal Contents/Frameworks/Lib.framework\n"
           "invalid-signature Contents/MacOS/helper arm64\n"
           "invalid-signature Contents/PlugIns/Plugin.bundle/Contents/MacOS/"
           "Plugin arm64\n");
}

TEST("nested code that was replaced") {
  // The new code is signed well, but not by whom the app expects.
  const harness::SignedCode code;
  const std::string app = harness::makeApp();
  code.sign(app, "developer-id", {"--deep"});
  code.sign(app + "/Contents/MacOS/helper", "developer-id",
            {"-i", "com.example.other"});
  CHECK_EQ(code.check(app), "broken-seal\n");
}

TEST("a version of a framework that is not the current one") {
  const harness::SignedCode code;
  const std::string app = harness::makeApp();
  const std::string versions =
      "App.app/Contents/Frameworks/Lib.framework/Versions/";
  std::string info;
  REQUIRE(ut::readFile(ut::tmpDir() + "/" + versions +
                           "A/Resources/Info.plist",
                       info));
  harness::copyProgram("arm64-dylib", versions + "B/Lib");
  REQUIRE(ut::writeFile(ut::tmpDir() + "/" + versions +
                            "B/Resources/Info.plist",
                        info));
  code.sign(app + "/Contents/Frameworks/Lib.framework", "developer-id",
            {"--bundle-version", "B"});
  code.sign(app, "developer-id", {"--deep"});
  CHECK_EQ(code.check(app), "");

  harness::damage(ut::tmpDir() + "/" + versions + "B/Lib");
  CHECK_EQ(code.check(app), "invalid-signature Contents/Frameworks/"
                            "Lib.framework/Versions/B/Lib arm64\n");
}

TEST("a bundle whose main code is a script") {
  const harness::SignedCode code;
  const std::string app = harness::makeApp();
  REQUIRE(ut::writeFile(app + "/Contents/MacOS/App", "#!/bin/sh\n", 0755));

  for (const char *path : {"/Contents/MacOS/helper",
                           "/Contents/Frameworks/Lib.framework",
                           "/Contents/PlugIns/Plugin.bundle"})
    code.sign(app + path);

  // Apple's service accepts it without a signature, but not nested code that
  // is wrong.
  CHECK_EQ(code.check(app), "");
  REQUIRE(ut::writeFile(app + "/Contents/PlugIns/Plugin.bundle/Contents/"
                              "Resources/x",
                        "x"));
  CHECK_EQ(code.check(app), "broken-seal Contents/PlugIns/Plugin.bundle\n");
}

TEST("files that are not checked are counted") {
  const harness::SignedCode code;
  const std::string app = harness::makeApp();
  const std::string contents = app + "/Contents";
  REQUIRE(ut::writeFile(contents + "/MacOS/data.txt", "data"));
  REQUIRE(ut::writeFile(contents + "/MacOS/run.sh", "#!/bin/sh\n", 0755));

  for (int i = 0; i < 4; ++i)
    REQUIRE(ut::writeFile(contents + "/Resources/" + std::to_string(i) +
                              ".py",
                          "#!/usr/bin/python3\n"));

  REQUIRE(ut::writeFile(contents + "/Resources/lib.a", "!<arch>\n"));
  REQUIRE(ut::writeFile(contents + "/Resources/x.jar", "PK\x03\x04"));
  harness::copyProgram("arm64-object", "App.app/Contents/Resources/x.o");
  code.sign(app, "developer-id", {"--deep"});
  CHECK_EQ(code.check(app), "file-in-macos Contents/MacOS/data.txt\n");

  const harness::Result result = code.run({"check", app});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "not checked: scripts [script]\n"
                             "  " + contents + "/MacOS/run.sh\n"
                             "  " + contents + "/Resources/0.py\n"
                             "  " + contents + "/Resources/1.py\n"
                             "  and 2 more (--json names all)\n");
  CHECK_CONTAINS(result.out, "[static-library]\n");
  CHECK_CONTAINS(result.out, "[object-file]\n");
  CHECK_CONTAINS(result.out, "[archive]\n");
  CHECK_CONTAINS(result.out, ": 0 errors, 1 warning, 8 not checked.\n");

  // A warning counts as an error with --strict.
  CHECK_EQ(code.run({"check", "--strict", app}).status, 1);
  CHECK(!ut::contains(code.run({"check", "--strict", app}).out,
                      "No known problem"));
}

TEST("JSON") {
#ifdef __APPLE__
  // APFS refuses names that are not UTF-8.
  const std::string name = "t\x01l", jsonName = name;
#else
  const std::string name = "t\xff\x01l", jsonName = "t\\xff\x01l";
#endif
  const harness::SignedCode code;
  const std::string path = harness::copyProgram("arm64-exe", name);
  const harness::Result result = code.run({"check", "--json", path});
  CHECK_EQ(result.status, 1);
  json::Value root;
  REQUIRE(json::parse(result.out, root));
  CHECK_EQ(root["knownProblems"].boolean, true);
  CHECK_EQ(root["machOFiles"].string, "1");
  CHECK_EQ(root["errors"].string, "1");
  CHECK_EQ(root["findings"][0]["id"].string, "unsigned");
  CHECK_EQ(root["findings"][0]["path"].string,
           ut::tmpDir() + "/" + jsonName);
  CHECK(!root["findings"][0]["advice"].string.empty());

  // Control characters do not reach the terminal.
  CHECK_CONTAINS(code.run({"check", path}).out,
                 "/" + name.substr(0, name.size() - 2) + "\\x01l (arm64)\n");
}

TEST("what cannot be read is not good") {
  const harness::SignedCode code;
  const std::string dir = ut::tmpDir() + "/dir";
  REQUIRE(ut::makeDirs(dir));

  harness::Result result = code.run({"check", dir});
  CHECK_EQ(result.status, 2);
  CHECK_EQ(result.out, "");
  CHECK_CONTAINS(result.err, ": no Mach-O program, library or bundle found.");

  result = code.run({"check", dir + "/none"});
  CHECK_EQ(result.status, 2);
  CHECK_EQ(result.err,
           "notarytool: " + dir + "/none: No such file or directory\n");

  if (geteuid() == 0)
    return;

  harness::copyProgram("arm64-exe", "dir/tool");
  REQUIRE(!chmod((dir + "/tool").c_str(), 0));
  result = code.run({"check", dir});
  CHECK_EQ(result.status, 2);
  CHECK_EQ(result.err, "notarytool: " + dir + "/tool: Permission denied\n");
}

TEST("the command line") {
  const harness::SignedCode code;
  harness::Result result = code.run({});
  CHECK_EQ(result.status, 2);
  CHECK(util::startsWith(result.err, "usage: notarytool check "));
  CHECK_EQ(code.run({"check"}).status, 2);
  CHECK_EQ(code.run({"check", "--unknown", "x"}).err.substr(0, 40),
           "notarytool: unknown option '--unknown'\nu");
  CHECK_CONTAINS(code.run({"cheque", "x"}).err, "unknown command 'cheque'\n");

  for (const char *command : {"submit", "wait", "info", "log", "history"}) {
    ut::Context context(command);
    result = code.run({command, "x"});
    CHECK_EQ(result.status, 2);
    CHECK_EQ(result.out, "");
    CHECK_CONTAINS(result.err,
                   "notarytool: '" + std::string(command) +
                       "' is not supported: this program does not contact "
                       "Apple's notary service.");
  }

  result = code.run({"--help"});
  CHECK_EQ(result.status, 0);
  CHECK(util::startsWith(result.out, "usage: notarytool check "));
  result = code.run({"--version"});
  CHECK_EQ(result.status, 0);
  CHECK(util::startsWith(result.out, "OSXCross notarytool "));
}
