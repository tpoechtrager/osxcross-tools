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
#include "common/tests/harness/macho-fixtures.h"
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
    std::vector<std::string> all = {"CODE_SIGN_IDENTITY=Apple Development",
                                    "DEVELOPMENT_TEAM=TEAM123456"};
    all.insert(all.end(), args.begin(), args.end());
    return run(all);
  }

  // Without identity and team, which the project then gives.
  ut::RunResult run(const std::vector<std::string> &args) {
    std::vector<std::string> all = {"CODE_SIGNING_ALLOWED=YES",
                                    "-provisioningProfilePath", profiles};
    all.insert(all.end(), args.begin(), args.end());
    std::vector<std::string> environment = {
        "PATH=" + bin + ":/usr/bin:/bin",
        "XB_TEST_PROFILE_ROOT=" + pki + "/root.der"};

    if (!linked.empty())
      environment.push_back("FAKE_LINKED=" + linked);

    return harness::runProgram(all, project, environment);
  }

  // Links a real Mach-O file and signs with the codesign of this repository;
  // 'change' is a line of shell that can change its arguments.
  void useCodesign(const std::string &change = std::string()) {
    const util::Bytes code = harness::readMachO("arm64-ios");
    linked = ut::tmpDir() + "/linked";
    REQUIRE(ut::writeFile(linked, std::string(code.begin(), code.end()), 0755));
    REQUIRE(ut::writeFile(bin + "/codesign",
                          "#!/bin/sh\n"
                          "echo \"codesign $*\" >> '" +
                              harness::toolLog() + "'\n" + change +
                              "exec '" + UT_CODESIGN + "' \"$@\"\n",
                          0755));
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
  std::string linked; // what the fake linker writes
};

// The ios-extensions project, whose copies are signed on copy.
struct Extensions : Fixture {
  Extensions() : Fixture("ios-extensions") {
    std::string text = read();

    for (size_t at = text.find("RemoveHeadersOnCopy,");
         at != std::string::npos;
         at = text.find("RemoveHeadersOnCopy,", at + 40))
      text.insert(at, "CodeSignOnCopy, ");

    write(text);
    add("All", {"--development", "--app-id", "org.example.*", "--device",
                "0000-2"});
  }

  std::string pbxproj() const {
    return project + "/ios-extensions.xcodeproj/project.pbxproj";
  }

  std::string read() const {
    std::string text;
    REQUIRE(ut::readFile(pbxproj(), text));
    return text;
  }

  void write(const std::string &text) {
    REQUIRE(ut::writeFile(pbxproj(), text));
  }

  // Copies a bundle that no target builds, with a profile for the device,
  // instead of the extension of a target.
  void usePrebuilt(const std::string &target, const std::string &device,
                   const std::string &certificate = "development") {
    const std::string name = "Prebuilt" + target;
    const std::string dir = project + "/" + name + ".appex";
    const std::string file = harness::makeProfile(
        pki, name + ".mobileprovision",
        {"--platform", "iOS", "--name", name, "--app-id", "org.example.*",
         "--certificate", pki + "/" + certificate + ".pem", "--device", device,
         "--development"});
    std::string profile;
    REQUIRE(ut::readFile(file, profile));
    REQUIRE(ut::makeDirs(dir));
    REQUIRE(ut::writeFile(dir + "/embedded.mobileprovision", profile));
    REQUIRE(ut::writeFile(dir + "/" + name, "code", 0755));
    REQUIRE(ut::writeFile(dir + "/Info.plist",
                          "<plist version=\"1.0\"><dict>"
                          "<key>CFBundleExecutable</key><string>" +
                              name + "</string></dict></plist>\n"));

    std::string text = read();
    const size_t path = text.find("path = " + target + ".appex;");
    REQUIRE(path != std::string::npos);
    const size_t open = text.rfind(" = {", path);
    const size_t start = text.rfind('\t', open) + 1;
    const std::string id = text.substr(start, open - start);
    const std::string reference = "fileRef = " + id + ";";
    const size_t use = text.find(reference);
    REQUIRE(use != std::string::npos);
    const std::string added = target == "Share" ? "AAAA0000AAAA0000AAAA0001"
                                                : "AAAA0000AAAA0000AAAA0002";
    text.replace(use, reference.size(), "fileRef = " + added + ";");
    const size_t end = text.find("/* End PBXFileReference section */");
    REQUIRE(end != std::string::npos);
    text.insert(end, "\t\t" + added +
                         " = {isa = PBXFileReference; lastKnownFileType = "
                         "\"wrapper.app-extension\"; path = " +
                         name + ".appex; sourceTree = \"<group>\"; };\n");
    // The new file must be in a group to have a path.
    const size_t children = text.find("children = (");
    REQUIRE(children != std::string::npos);
    text.insert(children + 12, "\n" + added + ",");
    write(text);
  }

  // Sets build settings of a target, over those of its configurations.
  void set(const std::string &plist, const std::string &settings) {
    std::string text = read();
    const std::string mark = "INFOPLIST_FILE = \"" + plist + "\";";
    const std::string identity = "CODE_SIGN_IDENTITY = \"-\";";

    for (size_t at = text.find(mark); at != std::string::npos;
         at = text.find(mark, at + mark.size())) {
      const size_t start = text.rfind(identity, at);
      REQUIRE(start != std::string::npos);
      text.replace(start, identity.size(), settings);
      at = text.find(mark, start);
    }

    write(text);
  }

  std::vector<std::string> all(const std::vector<std::string> &more = {}) {
    std::vector<std::string> args = {"-target",   "Host", "-sdk", "iphoneos",
                                     "ARCHS=arm64",
                                     "CODE_SIGN_STYLE=Automatic"};
    args.insert(args.end(), more.begin(), more.end());
    return args;
  }
};

size_t countSignatures() {
  const std::string log = harness::readToolLog("codesign");
  size_t count = 0;

  for (size_t at = log.find("--sign "); at != std::string::npos;
       at = log.find("--sign ", at + 1))
    ++count;

  return count;
}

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

}

TEST("an identity that does not exist is an error") {
  Fixture f;
  f.add("Dev", {"--development"});
  f.useCodesign();
  const ut::RunResult result = f.build({"CODE_SIGN_IDENTITY=Nobody"});
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out + result.err, "Nobody: no identity found");
}

TEST("an identity that no profile allows signs without one") {
  Fixture f;
  f.useCodesign();
  const ut::RunResult result = f.build({});

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  CHECK_CONTAINS(result.out, "warning: no provisioning profile");
}

TEST("a signature that does not match the profile fails the build") {
  Fixture f;
  f.add("Dev", {"--development"});
  f.useCodesign();
  ut::RunResult result = f.build({});

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  f.useCodesign("case \" $* \" in *\" --sign \"*) "
                "set -- --identifier other \"$@\" ;; esac\n");
  result = f.build({"-configuration", "Debug"});
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out, "ValidateProvisionedSignature");
}

TEST("a file identity signs again without a profile") {
  Fixture f;
  const std::string file = ut::tmpDir() + "/signing.pem";
  const auto use = [&](const std::string &kind) {
    std::string identity;
    REQUIRE(ut::readFile(f.pki + "/" + kind + "-identity.pem", identity));
    REQUIRE(ut::writeFile(file, identity, 0600));
  };
  const std::vector<std::string> args = {"CODE_SIGN_IDENTITY=" + file,
                                         "CODE_SIGN_STYLE=Manual"};
  use("development");
  CHECK_EQ(f.build(args).exitCode, 0);
  CHECK_EQ(f.build(args).exitCode, 0);
  CHECK_EQ(countSignatures(), 1u);
  use("development-ec");
  CHECK_EQ(f.build(args).exitCode, 0);
  CHECK_EQ(countSignatures(), 2u);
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

TEST("a copy with a profile is signed with what was checked") {
  Extensions f;
  f.usePrebuilt("Share", "0000-1");
  const std::vector<std::string> manual = f.all({"CODE_SIGN_STYLE=Manual"});
  ut::RunResult result = f.build(manual);

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  // The host has no profile; the copy still gets the certificate by its SHA-1.
  const std::string log = util::asciiLower(harness::readToolLog("codesign"));
  CHECK_CONTAINS(log, "--sign " + f.fingerprint() + " ");
  CHECK_CONTAINS(log, "--test-requirement =certificate leaf = h\"" +
                          f.fingerprint() + "\"");

  std::vector<std::string> flags = manual;
  flags.push_back("OTHER_CODE_SIGN_FLAGS=--sign -");
  result = f.build(flags);
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out, "OTHER_CODE_SIGN_FLAGS has '--sign'");
}

TEST("a copy whose profile does not allow the certificate fails") {
  Extensions f;
  f.usePrebuilt("Share", "0000-1", "distribution");
  const ut::RunResult result = f.build(f.all());
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out, "cannot be signed again");
}

TEST("the whole product needs a device in common") {
  Extensions f;
  f.usePrebuilt("Share", "0000-1");
  f.usePrebuilt("Query", "0000-2");
  const ut::RunResult result = f.build(f.all());
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out, "has no device in common");
}

TEST("--deep is refused only with code that has its own profile") {
  Extensions f;
  f.usePrebuilt("Share", "0000-1");
  ut::RunResult result =
      f.build(f.all({"OTHER_CODE_SIGN_FLAGS=--deep"}));
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out, "OTHER_CODE_SIGN_FLAGS has '--deep'");

  Fixture plain;
  plain.add("Dev", {"--development"});
  result = plain.build({"OTHER_CODE_SIGN_FLAGS=--deep"});

  if (result.exitCode != 0)
    FAIL(result.out + result.err);
}

TEST("a dependency of another team cannot be embedded") {
  Extensions f;
  const std::string file = harness::makeProfile(
      f.pki, "Other.mobileprovision",
      {"--platform", "iOS", "--name", "Other", "--team", "OTHER99999",
       "--app-id", "org.example.Host.Share", "--certificate",
       f.pki + "/profile-signing.pem", "--development", "--device", "0000-1"});
  std::string data;
  REQUIRE(ut::readFile(file, data));
  REQUIRE(ut::writeFile(f.profiles + "/Other.mobileprovision", data));
  const std::string own =
      "CODE_SIGN_IDENTITY = \"Apple Development\"; "
      "DEVELOPMENT_TEAM = TEAM123456;";
  f.set("Host-Info.plist", own);
  f.set("Query-Info.plist", own);
  f.set("Share-Info.plist", "CODE_SIGN_IDENTITY = \"" + f.pki +
                                "/profile-signing-identity.pem\"; "
                                "DEVELOPMENT_TEAM = OTHER99999;");
  const ut::RunResult result = f.run(f.all());
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out, "is signed by the team OTHER99999");
}

TEST("a dependency with another certificate of the team is a warning") {
  Extensions f;
  const std::string file = harness::makeProfile(
      f.pki, "Ec.mobileprovision",
      {"--platform", "iOS", "--name", "Ec", "--app-id",
       "org.example.Host.Share", "--certificate",
       f.pki + "/development-ec.pem", "--development", "--device", "0000-1"});
  std::string data;
  REQUIRE(ut::readFile(file, data));
  REQUIRE(ut::writeFile(f.profiles + "/Ec.mobileprovision", data));
  const std::string team = " DEVELOPMENT_TEAM = TEAM123456;";
  const std::string own =
      "CODE_SIGN_IDENTITY = \"Apple Development\";" + team;
  f.set("Host-Info.plist", own);
  f.set("Query-Info.plist", own);
  f.set("Share-Info.plist", "CODE_SIGN_IDENTITY = \"" + f.pki +
                                "/development-ec-identity.pem\";" + team);
  const ut::RunResult result = f.run(f.all());

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  CHECK_CONTAINS(result.out, "Share.appex is signed with another certificate");
}
