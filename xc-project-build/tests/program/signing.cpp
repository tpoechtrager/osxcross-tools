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

// Builds with provisioning profiles of a test PKI and a codesign that only
// records its arguments.

#include <cctype>
#include <string>

#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/crypto/x509/x509.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/profiles.h"
#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

const char *const BundleID = "org.example.ios-app";

// A copy of the iOS app project, the PKI with its development identity in the
// default keychain and a directory of profiles.
struct Fixture {
  explicit Fixture(const std::string &name = "ios-app")
      : bin(harness::makeFakeToolchain()), pki(harness::makeApplePKI()),
        project(harness::copyProject(name)),
        profiles(ut::tmpDir() + "/profiles") {
    REQUIRE(ut::makeDirs(profiles));
    const std::string keys = ut::tmpDir() + "/.config/osxcross/keychains";
    REQUIRE(ut::makeDirs(keys));
    std::string identity;
    REQUIRE(ut::readFile(pki + "/development-identity.pem", identity));
    REQUIRE(ut::writeFile(keys + "/development.pem", identity, 0600));
    harness::runOpenSSL({"x509", "-in", pki + "/root.pem", "-outform", "DER",
                         "-out", pki + "/root.der"});
  }

  void add(const std::string &name, const std::vector<std::string> &options) {
    std::vector<std::string> all = {"--platform",    "iOS",
                                    "--name",        name,
                                    "--app-id",      BundleID,
                                    "--certificate", pki + "/development.pem",
                                    "--device",      "0000-1"};
    all.insert(all.end(), options.begin(), options.end());
    const std::string path =
        harness::makeProfile(pki, name + ".mobileprovision", all);
    std::string data;
    REQUIRE(ut::readFile(path, data));
    REQUIRE(ut::writeFile(profiles + "/" + name + ".mobileprovision", data));
  }

  ut::RunResult build(const std::vector<std::string> &args) {
    std::vector<std::string> all = {"CODE_SIGNING_ALLOWED=YES",
                                    "CODE_SIGN_IDENTITY=Apple Development",
                                    "DEVELOPMENT_TEAM=TEAM123456",
                                    "-provisioningProfilePath", profiles};
    all.insert(all.end(), args.begin(), args.end());
    return harness::runProgram(
        all, project,
        {"PATH=" + bin + ":/usr/bin:/bin",
         "XB_TEST_PROFILE_ROOT=" + pki + "/root.der"});
  }

  // The SHA-1 of the development certificate, as openssl computes it.
  std::string fingerprint() const {
    const ut::RunResult result = harness::runOpenSSL(
        {"x509", "-in", pki + "/development.pem", "-noout", "-fingerprint",
         "-sha1"});
    const size_t start = result.out.find('=');
    REQUIRE(result.exitCode == 0 && start != std::string::npos);
    std::string hex;

    for (size_t i = start + 1; i < result.out.size(); ++i) {
      if (std::isxdigit(static_cast<unsigned char>(result.out[i])))
        hex += result.out[i];
    }

    return util::asciiLower(hex);
  }

  std::string app() const {
    return project + "/build/Release-iphoneos/ios-app.app";
  }

  // The entitlements that codesign got.
  plist::Value entitlements() {
    const std::string log = harness::readToolLog("codesign");
    const size_t option = log.find("--entitlements ");
    REQUIRE(option != std::string::npos);
    const size_t path = option + 15;
    std::string text;
    REQUIRE(ut::readFile(log.substr(path, log.find(' ', path) - path), text));
    plist::Value value;
    REQUIRE(plist::parse(text, value));
    return value;
  }

  std::string bin, pki, project, profiles;
};

} // unnamed namespace

TEST("a profile is embedded and gives its entitlements") {
  Fixture f;
  f.add("Dev", {"--development"});
  const ut::RunResult result = f.build({});
  CHECK_EQ(result.exitCode, 0);

  std::string embedded, profile;
  CHECK(ut::readFile(f.app() + "/embedded.mobileprovision", embedded));
  CHECK(ut::readFile(f.profiles + "/Dev.mobileprovision", profile));
  CHECK(embedded == profile);

  const plist::Value value = f.entitlements();
  CHECK_EQ(value["application-identifier"].string,
           std::string("TEAM123456.") + BundleID);
  CHECK_EQ(value["com.apple.developer.team-identifier"].string, "TEAM123456");
  CHECK(value["get-task-allow"].boolean);
  CHECK(value["com.apple.security.get-task-allow"].type == plist::Value::NONE);
  CHECK(value["keychain-access-groups"].type == plist::Value::NONE);

  // codesign gets the certificate of the profile, by its SHA-1.
  const std::string log = harness::readToolLog("codesign");
  CHECK_NOT_CONTAINS(log, "Apple Development");
  CHECK_CONTAINS(util::asciiLower(log), "--sign " + f.fingerprint() + " ");
}

TEST("a profile that is gone leaves the bundle") {
  Fixture f;
  f.add("Dev", {"--development"});
  CHECK_EQ(f.build({}).exitCode, 0);
  CHECK(util::pathExists(f.app() + "/embedded.mobileprovision"));
  CHECK_EQ(ut::writeFile(f.profiles + "/Dev.mobileprovision", "broken"), true);
  const ut::RunResult result = f.build({});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "no provisioning profile for bundle identifier "
                             "'org.example.ios-app' was found, the product is "
                             "signed without one");
  CHECK(!util::pathExists(f.app() + "/embedded.mobileprovision"));
}

TEST("without a profile, the build is as before unless one is required") {
  Fixture f;
  ut::RunResult result = f.build({});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "warning: no provisioning profile");
  CHECK_CONTAINS(harness::readToolLog("codesign"), "--sign Apple Development ");

  result = f.build({"PROVISIONING_PROFILE_REQUIRED=YES"});
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out, "\"ios-app\" requires a provisioning profile");

  result = f.build({"PROVISIONING_PROFILE_SPECIFIER=Nope"});
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out, "No installed provisioning profile matches "
                             "PROVISIONING_PROFILE_SPECIFIER 'Nope'");
}

TEST("a manual build takes only a named profile") {
  Fixture f;
  f.add("Dev", {"--development"});
  ut::RunResult result = f.build({"CODE_SIGN_STYLE=Manual"});
  CHECK_EQ(result.exitCode, 0);
  CHECK(!util::pathExists(f.app() + "/embedded.mobileprovision"));
  result = f.build(
      {"CODE_SIGN_STYLE=Manual", "PROVISIONING_PROFILE_SPECIFIER=Dev"});
  CHECK_EQ(result.exitCode, 0);
  CHECK(util::pathExists(f.app() + "/embedded.mobileprovision"));
}

TEST("a named profile without the signing certificate fails the build") {
  Fixture f;
  f.add("Dev", {"--development"});
  ut::RunResult result = f.build(
      {"CODE_SIGN_IDENTITY=Nobody", "PROVISIONING_PROFILE_SPECIFIER=Dev"});
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out,
                 "doesn't include signing certificate 'Nobody'");
  CHECK_EQ(harness::readToolLog("codesign"), "");

  // Without a name, the product is signed without a profile, as before.
  result = f.build({"CODE_SIGN_IDENTITY=Nobody"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "doesn't include signing certificate 'Nobody'");
  CHECK_CONTAINS(harness::readToolLog("codesign"), "--sign Nobody ");
}

TEST("a newer profile that cannot be used does not win") {
  Fixture f;
  f.add("Dev", {"--development", "--created", "10"});
  const std::string path = harness::makeProfile(
      f.pki, "Store.mobileprovision",
      {"--platform", "iOS", "--name", "Store", "--app-id", BundleID,
       "--certificate", f.pki + "/distribution.pem", "--created", "1"});
  std::string data;
  REQUIRE(ut::readFile(path, data));
  REQUIRE(ut::writeFile(f.profiles + "/Store.mobileprovision", data));
  const ut::RunResult result = f.build({});
  CHECK_EQ(result.exitCode, 0);
  std::string embedded, expected;
  CHECK(ut::readFile(f.app() + "/embedded.mobileprovision", embedded));
  CHECK(ut::readFile(f.profiles + "/Dev.mobileprovision", expected));
  CHECK(embedded == expected);
}

TEST("flags that override the profile fail the build") {
  Fixture f;
  f.add("Dev", {"--development"});
  const ut::RunResult result = f.build({"OTHER_CODE_SIGN_FLAGS=--sign -"});
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out, "OTHER_CODE_SIGN_FLAGS has '--sign'");
  CHECK_EQ(harness::readToolLog("codesign"), "");
}

TEST("the signature is checked against the profile") {
  Fixture f;
  f.add("Dev", {"--development"});
  CHECK_EQ(f.build({}).exitCode, 0);
  CHECK_CONTAINS(harness::readToolLog("codesign"),
                 std::string("--test-requirement =identifier \"") + BundleID +
                     "\" and certificate leaf = H\"");
}

TEST("a product with another identifier than its profile is not signed") {
  Fixture f;
  f.add("Dev", {"--development"});
  REQUIRE(ut::writeFile(f.project + "/Other.plist",
                        "<plist version=\"1.0\"><dict>"
                        "<key>CFBundleIdentifier</key>"
                        "<string>org.example.other</string></dict></plist>\n"));
  const ut::RunResult result = f.build(
      {"GENERATE_INFOPLIST_FILE=NO", "INFOPLIST_FILE=Other.plist"});
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out, "'org.example.other'");
  CHECK_EQ(harness::readToolLog("codesign"), "");
}

TEST("another identity in the same file signs again") {
  Fixture f;
  f.add("Dev",
        {"--development", "--certificate", f.pki + "/development-ec.pem"});
  const std::string file = ut::tmpDir() + "/signing.pem";
  const auto use = [&](const std::string &kind) {
    std::string identity;
    REQUIRE(ut::readFile(f.pki + "/" + kind + "-identity.pem", identity));
    REQUIRE(ut::writeFile(file, identity, 0600));
  };
  const auto countSigned = [] {
    const std::string log = harness::readToolLog("codesign");
    size_t count = 0;

    for (size_t at = log.find("--sign "); at != std::string::npos;
         at = log.find("--sign ", at + 1))
      ++count;

    return count;
  };
  const std::vector<std::string> args = {"CODE_SIGN_IDENTITY=" + file};
  use("development");
  CHECK_EQ(f.build(args).exitCode, 0);
  CHECK_EQ(countSigned(), 1u);
  CHECK_EQ(f.build(args).exitCode, 0);
  CHECK_EQ(countSigned(), 1u);
  use("development-ec");
  CHECK_EQ(f.build(args).exitCode, 0);
  CHECK_EQ(countSigned(), 2u);
}

TEST("a named destination device must be in the profile") {
  Fixture f;
  f.add("Dev", {"--development"});
  const std::vector<std::string> args = {
      "PROVISIONING_PROFILE_SPECIFIER=Dev", "-destination",
      "platform=iOS,id=0000-9"};
  ut::RunResult result = f.build(args);
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out + result.err, "doesn't include the device 0000-9");
  result = f.build({"PROVISIONING_PROFILE_SPECIFIER=Dev", "-destination",
                    "platform=iOS,id=0000-1"});
  CHECK_EQ(result.exitCode, 0);
}

TEST("-dry-run shows the profile step and keeps the identity") {
  Fixture f;
  f.add("Dev", {"--development"});
  const ut::RunResult result = f.build({"-dry-run"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "/embedded.mobileprovision");
  CHECK_CONTAINS(result.out, "--sign Apple\\ Development ");
}

TEST("extensions with profiles of their own are not signed on copy") {
  Fixture f("ios-extensions");
  const std::string path =
      f.project + "/ios-extensions.xcodeproj/project.pbxproj";
  std::string text;
  REQUIRE(ut::readFile(path, text));

  for (size_t at = text.find("RemoveHeadersOnCopy,"); at != std::string::npos;
       at = text.find("RemoveHeadersOnCopy,", at + 40)) {
    text.insert(at, "CodeSignOnCopy, ");
  }

  REQUIRE(ut::writeFile(path, text));
  f.add("All", {"--development", "--app-id", "org.example.*"});
  const ut::RunResult result =
      f.build({"-alltargets", "-sdk", "iphoneos", "ARCHS=arm64",
               "CODE_SIGN_STYLE=Automatic"});
  CHECK_EQ(result.exitCode, 0);

  for (const char *nested : {"PlugIns/Share.appex", "Extensions/Query.appex"})
    CHECK(util::pathExists(f.project + "/build/Release-iphoneos/Host.app/" +
                           nested + "/embedded.mobileprovision"));

  CHECK_NOT_CONTAINS(harness::readToolLog("codesign"), "--preserve-metadata");
  // They are checked against the profile of the app instead.
  CHECK_CONTAINS(result.out, "builtin-checkEmbeddedProfile");
}

TEST("a required profile needs a bundle identifier") {
  Fixture f;
  const ut::RunResult result = f.build(
      {"PRODUCT_BUNDLE_IDENTIFIER=", "PROVISIONING_PROFILE_REQUIRED=YES"});
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out, "has no bundle identifier");
}

TEST("copied code gets the identity of the product with a profile") {
  Fixture f("multi-target");
  const std::string path = harness::makeProfile(
      f.pki, "Mac.provisionprofile",
      {"--platform", "OSX", "--name", "Mac", "--app-id", "org.example.App",
       "--certificate", f.pki + "/development.pem", "--development",
       "--device", "0000-1"});
  std::string data;
  REQUIRE(ut::readFile(path, data));
  REQUIRE(ut::writeFile(f.profiles + "/Mac.provisionprofile", data));
  const ut::RunResult result = harness::runProgram(
      {"-target", "App", "PROVISIONING_PROFILE_SPECIFIER=Mac",
       "DEVELOPMENT_TEAM=TEAM123456",
       "CODE_SIGN_IDENTITY=Apple Development",
       "-provisioningProfilePath", f.profiles},
      f.project,
      {"PATH=" + f.bin + ":/usr/bin:/bin",
       "XB_TEST_PROFILE_ROOT=" + f.pki + "/root.der"});

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  const std::string log = util::asciiLower(harness::readToolLog("codesign"));
  const size_t copy = log.find("app.app/contents/frameworks/core.framework");
  REQUIRE(copy != std::string::npos);
  const size_t line = log.rfind('\n', copy);
  CHECK_CONTAINS(log.substr(line + 1, copy - line),
                 "--sign " + f.fingerprint() + " ");
}
