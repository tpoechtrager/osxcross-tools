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

// --check-profiles (extension), with profiles and certificates that the
// tests make. tests/harness/trust.cpp puts the test root in place of
// Apple's.

#include <string>

#include "common/base/macho/file.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/crypto/crypto.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/macho-fixtures.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/profiles.h"
#include "harness/bundles.h"
#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

const char *const Team = "TEAM123456";

struct Lab {
  Lab() : pki(harness::makeApplePKI()), count(0) {
    harness::runOpenSSL({"x509", "-in", pki + "/root.pem", "-outform", "DER",
                         "-out", pki + "/root.der"});
  }

  // Writes a profile for TEAM123456.<appID> into the bundle: a development
  // profile for one device with the development certificate, and 'options'
  // of mkprofile.py after that.
  void addProfile(const std::string &bundle, const std::string &appID,
                  const std::vector<std::string> &options =
                      std::vector<std::string>()) {
    const bool mac = util::isDirectory(bundle + "/Contents");
    std::vector<std::string> all = {
        "--app-id",     appID,
        "--platform",   mac ? "OSX" : "iOS",
        "--certificate", pki + "/development.pem",
        "--development", "--device",
        "D1"};

    // --platform adds up, so that a test can replace the usual one only by
    // leaving it out here.
    for (size_t i = 0; i + 1 < options.size(); ++i) {
      if (options[i] == "--platform")
        all.erase(all.begin() + 2, all.begin() + 4);
    }

    all.insert(all.end(), options.begin(), options.end());
    const std::string file = harness::makeProfile(
        pki, "p" + std::to_string(++count), all);
    std::string data;
    REQUIRE(ut::readFile(file, data));
    REQUIRE(ut::writeFile(bundle + (mac ? "/Contents/embedded.provisionprofile"
                                        : "/embedded.mobileprovision"),
                          data));
  }

  ut::RunResult run(const std::vector<std::string> &args) {
    return harness::runCodesign(
        args, {"CODESIGN_TEST_PROFILE_ROOT=" + pki + "/root.der",
               "CODESIGN_TEST_TEAM=1"});
  }

  ut::RunResult check(const std::string &path,
                      std::vector<std::string> args = {"-v"}) {
    args.push_back("--check-profiles");
    args.push_back(path);
    return run(args);
  }

  // Signs with the development certificate, or ad hoc with identity "-".
  void sign(const std::string &path, const plist::Value &entitlements,
            const std::string &identity = "Test Person") {
    std::vector<std::string> args = {"-f", "-s", identity, "--keychain", pki};

    if (entitlements.size() > 0) {
      const std::string file =
          ut::tmpDir() + "/e" + std::to_string(++count) + ".plist";
      REQUIRE(ut::writeFile(file, plist::writeXML(entitlements)));
      args.insert(args.end(), {"--entitlements", file});
    }

    args.push_back(path);
    const ut::RunResult result = run(args);
    // It says that it replaces a signature, but nothing else.
    REQUIRE(result.exitCode == 0);
  }

  std::string pki;
  int count;
};

// A bundle at 'path' with the Mach-O fixture as its program: with Contents/
// for macOS and Mac Catalyst files.
std::string makeBundle(const std::string &path, const std::string &identifier,
                       const std::string &fixture) {
  const bool mac = fixture == "arm64-exe" || fixture == "x86_64-exe" ||
                   fixture == "arm64-maccatalyst";
  const std::string content = mac ? path + "/Contents" : path;
  std::string name = util::getBaseName(path);
  name.resize(name.rfind('.'));
  REQUIRE(ut::makeDirs(mac ? content + "/MacOS" : content));
  harness::writeInfoPlist(content + "/Info.plist", identifier, name);
  REQUIRE(ut::writeFile((mac ? content + "/MacOS/" : content + "/") + name,
                        util::toString(harness::readMachO(fixture)), 0755));
  return path;
}

plist::Value strings(const std::vector<std::string> &texts) {
  plist::Value array = plist::makeArray();

  for (const std::string &text : texts)
    array.append(plist::makeString(text));

  return array;
}

// The entitlements of a development build for iOS.
plist::Value entitlements(const std::string &identifier,
                          const std::string &prefix = Team) {
  plist::Value value = plist::makeDict();
  value.set("application-identifier",
            plist::makeString(prefix + "." + identifier));
  value.set("get-task-allow", plist::makeBoolean(true));
  return value;
}

plist::Value macEntitlements(const std::string &identifier) {
  plist::Value value = plist::makeDict();
  value.set("com.apple.application-identifier",
            plist::makeString(std::string(Team) + "." + identifier));
  return value;
}

// An iOS app with a valid profile, signed.
std::string makeApp(Lab &lab, const std::string &name = "A") {
  const std::string app = makeBundle(ut::tmpDir() + "/" + name + ".app",
                                     "org.example.a", "arm64-ios");
  lab.addProfile(app, "org.example.a");
  lab.sign(app, entitlements("org.example.a"));
  return app;
}

} // unnamed namespace

TEST("--check-profiles accepts an iOS app that fits its profile") {
  Lab lab;
  const std::string app = makeApp(lab);
  ut::RunResult result = lab.check(app);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.out, "");
  CHECK_EQ(result.exitCode, 0);

  result = lab.check(app, {"-vv"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.err, app + ": profile \"Test profile for "
                             "org.example.a\" (iOS App Development), expires ");
  CHECK_CONTAINS(result.err, " UTC\n");

  // The path of the program stands for its bundle.
  result = lab.check(app + "/A");
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);
}

TEST("--check-profiles accepts macOS and Mac Catalyst apps") {
  Lab lab;
  const std::string mac = makeBundle(ut::tmpDir() + "/M.app", "org.example.m",
                                     "arm64-exe");
  lab.addProfile(mac, "org.example.m",
                 {"--entitlement", "com.apple.developer.x=true"});
  plist::Value wanted = macEntitlements("org.example.m");
  wanted.set("com.apple.developer.x", plist::makeBoolean(true));
  lab.sign(mac, wanted);
  ut::RunResult result = lab.check(mac);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);

  const std::string catalyst = makeBundle(
      ut::tmpDir() + "/C.app", "org.example.c", "arm64-maccatalyst");
  lab.addProfile(catalyst, "org.example.c",
                 {"--entitlement",
                  "application-identifier=TEAM123456.org.example.c"});
  wanted = macEntitlements("org.example.c");
  wanted.set("application-identifier",
             plist::makeString("TEAM123456.org.example.c"));
  lab.sign(catalyst, wanted);
  result = lab.check(catalyst);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);

  wanted.set("application-identifier",
             plist::makeString("TEAM123456.org.example.other"));
  lab.sign(catalyst, wanted);
  result = lab.check(catalyst);
  CHECK_EQ(result.err,
           catalyst + ": arm64: the application-identifier entitlement is not "
                      "TEAM123456.org.example.c\n");
  CHECK_EQ(result.exitCode, 1);
}

TEST("--check-profiles finds what does not fit a profile") {
  Lab lab;
  const std::string app = makeBundle(ut::tmpDir() + "/A.app", "org.example.a",
                                     "arm64-ios");
  const auto expect = [&](const std::string &message) {
    const ut::RunResult result = lab.check(app);
    CHECK_EQ(result.exitCode, 1);
    CHECK_CONTAINS(result.err, app + ": " + message);
  };

  lab.sign(app, entitlements("org.example.a"));
  expect("the bundle has no provisioning profile (apps from the App Store");

  lab.addProfile(app, "org.example.a", {"--days", "5", "--created", "10"});
  lab.sign(app, entitlements("org.example.a"));
  expect("the profile \"Test profile for org.example.a\" has expired\n");

  lab.addProfile(app, "org.example.a", {"--platform", "tvOS"});
  lab.sign(app, entitlements("org.example.a"));
  expect("the profile \"Test profile for org.example.a\" is not one for iOS");

  lab.addProfile(app, "org.example.a",
                 {"--certificate", lab.pki + "/distribution.pem"});
  lab.sign(app, entitlements("org.example.a"), "Apple Distribution");
  CHECK_EQ(lab.check(app).exitCode, 0);

  lab.addProfile(app, "org.example.a",
                 {"--team", "OTHER12345", "--prefix", Team});
  lab.sign(app, entitlements("org.example.a"));
  expect("arm64: the profile \"Test profile for org.example.a\" is not one of "
         "the team TEAM123456\n");

  lab.addProfile(app, "org.example.a");
  lab.sign(app, entitlements("org.example.a"), "Apple Distribution");
  expect("arm64: the profile \"Test profile for org.example.a\" does not "
         "include the signing certificate\n");

  lab.sign(app, entitlements("org.example.a"), "-");
  expect("arm64: an ad hoc signature cannot use a profile\n");

  REQUIRE(ut::writeFile(app + "/embedded.mobileprovision", "no profile\n"));
  lab.sign(app, entitlements("org.example.a"));
  expect("the profile is not valid: ");
}

TEST("--check-profiles compares the application identifier") {
  Lab lab;
  const std::string app = makeBundle(ut::tmpDir() + "/A.app", "org.example.a",
                                     "arm64-ios");

  // The prefix of the identifier need not be the team.
  lab.addProfile(app, "org.example.*", {"--prefix", "PREFIX9999"});
  lab.sign(app, entitlements("org.example.a", "PREFIX9999"));
  ut::RunResult result = lab.check(app);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);

  lab.sign(app, entitlements("org.example.a"));
  result = lab.check(app);
  CHECK_CONTAINS(result.err, "arm64: the application-identifier entitlement "
                             "is not PREFIX9999.org.example.a\n");

  // Another app of the same wildcard.
  lab.sign(app, entitlements("org.example.other", "PREFIX9999"));
  result = lab.check(app);
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "is not PREFIX9999.org.example.a\n");

  // Two wrong entitlements are both reported.
  plist::Value wanted = entitlements("org.example.a", "PREFIX9999");
  wanted.set("aps-environment", plist::makeString("production"));
  wanted.set("com.apple.security.application-groups", strings({"group.x"}));
  lab.sign(app, wanted);
  result = lab.check(app);
  CHECK_CONTAINS(result.err, "aps-environment");
  CHECK_CONTAINS(result.err, "com.apple.security.application-groups");

  lab.addProfile(app, "org.other.*");
  lab.sign(app, entitlements("org.example.a"));
  result = lab.check(app);
  CHECK_CONTAINS(result.err, "does not cover TEAM123456.org.example.a\n");
}

TEST("--check-profiles needs profiles on macOS only for some entitlements") {
  Lab lab;
  const std::string app = makeBundle(ut::tmpDir() + "/M.app", "org.example.m",
                                     "arm64-exe");
  plist::Value sandbox = plist::makeDict();
  sandbox.set("com.apple.security.app-sandbox", plist::makeBoolean(true));
  lab.sign(app, sandbox, "-");
  ut::RunResult result = lab.check(app);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);

  sandbox.set("com.apple.security.application-groups",
              strings({"TEAM123456.*"}));
  lab.sign(app, sandbox);
  result = lab.check(app);
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": arm64: the entitlements need a provisioning "
                             "profile, and the bundle has none\n");

  plist::Value restricted = plist::makeDict();
  restricted.set("aps-environment", plist::makeString("production"));
  lab.sign(app, restricted, "-");
  result = lab.check(app);
  CHECK_EQ(result.exitCode, 1);
}

TEST("--check-profiles needs no profile for simulators") {
  Lab lab;
  const std::string app = makeBundle(ut::tmpDir() + "/A.app", "org.example.a",
                                     "arm64-iossim");
  lab.sign(app, entitlements("org.example.a"), "-");
  ut::RunResult result = lab.check(app);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);

  // LC_VERSION_MIN_IPHONEOS on an Intel CPU, as old simulator apps have it.
  util::Bytes program = harness::readMachO("x86_64-versionmin");
  bool patched = false;

  for (size_t i = 32; i + 4 < program.size() && !patched; i += 4) {
    if (program[i] == 0x24 && !program[i + 1] && !program[i + 2] &&
        !program[i + 3] && program[i + 4] == 16) {
      program[i] = 0x25;
      patched = true;
    }
  }

  REQUIRE(patched);
  REQUIRE(ut::writeFile(app + "/A", util::toString(program), 0755));
  lab.sign(app, entitlements("org.example.a"), "-");
  result = lab.check(app);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);
}

TEST("--check-profiles looks into all of the app") {
  Lab lab;
  const std::string app = makeBundle(ut::tmpDir() + "/A.app", "org.example.a",
                                     "arm64-ios");
  const std::string watch = app + "/Watch/W.app";
  const std::string extension = watch + "/PlugIns/E.appex";
  const std::string first = app + "/PlugIns/F.appex";
  const std::string second = app + "/PlugIns/G.appex";
  const std::string service = app + "/Frameworks/L.framework/XPCServices/X.xpc";

  makeBundle(extension, "org.example.a.w.e", "arm64_32-exe");
  lab.addProfile(extension, "org.example.a.w.e",
                 {"--platform", "watchOS", "--device", "W1"});
  lab.sign(extension, entitlements("org.example.a.w.e"));
  makeBundle(watch, "org.example.a.w", "arm64_32-exe");
  lab.addProfile(watch, "org.example.a.w",
                 {"--platform", "watchOS", "--device", "W1"});
  lab.sign(watch, entitlements("org.example.a.w"));

  for (const std::string &bundle : {first, second, service}) {
    const std::string id = "org.example.a." + util::getBaseName(bundle);
    makeBundle(bundle, id, "arm64-ios");
    lab.addProfile(bundle, id);
    lab.sign(bundle, entitlements(id));
  }

  REQUIRE(ut::makeDirs(app + "/Frameworks/L.framework"));
  harness::writeInfoPlist(app + "/Frameworks/L.framework/Info.plist",
                          "org.example.l", "L");
  REQUIRE(ut::writeFile(app + "/Frameworks/L.framework/L",
                        util::toString(harness::readMachO("arm64-dylib")),
                        0755));
  lab.sign(app + "/Frameworks/L.framework", plist::makeDict());
  lab.addProfile(app, "org.example.a");
  lab.sign(app, entitlements("org.example.a"));

  // -a is for the program of the outer bundle only; the watch app has none
  // for arm64.
  ut::RunResult result = lab.check(app, {"-v", "-a", "arm64"});
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);

  // Only the innermost one is wrong.
  lab.addProfile(extension, "org.example.a.w.e",
                 {"--platform", "watchOS", "--device", "W1", "--days", "5",
                  "--created", "10"});
  lab.sign(extension, entitlements("org.example.a.w.e"));
  lab.sign(watch, entitlements("org.example.a.w"));
  lab.sign(app, entitlements("org.example.a"));
  result = lab.check(app);
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, extension + ": the profile \"Test profile for "
                                   "org.example.a.w.e\" has expired\n");

  // Two wrong ones side by side and one in a framework, in the order of the
  // walk.
  lab.sign(service, entitlements("org.example.wrong"));
  lab.sign(first, entitlements("org.example.wrong"));
  lab.sign(second, entitlements("org.example.wrong"));
  lab.sign(app + "/Frameworks/L.framework", plist::makeDict());
  lab.sign(app, entitlements("org.example.a"));
  result = lab.check(app);
  const size_t atService = result.err.find(service + ": ");
  const size_t atFirst = result.err.find(first + ": ");
  const size_t atSecond = result.err.find(second + ": ");
  const size_t atWatch = result.err.find(extension + ": ");
  CHECK(atService != std::string::npos);
  CHECK(atService < atFirst);
  CHECK(atFirst < atSecond);
  CHECK(atSecond < atWatch);
  CHECK(atWatch != std::string::npos);
}

TEST("--check-profiles verifies each bundle before its profile") {
  Lab lab;
  const std::string app = makeBundle(ut::tmpDir() + "/A.app", "org.example.a",
                                     "arm64-ios");
  const std::string extension = app + "/PlugIns/E.appex";
  makeBundle(extension, "org.example.a.e", "arm64-ios");
  lab.addProfile(extension, "org.example.a.e");
  lab.sign(extension, entitlements("org.example.a.e"));
  // The app seals what is in the flat layout of iOS as plain files, so that
  // its signature stays valid with an extension that was changed before.
  REQUIRE(ut::writeFile(extension + "/Info.plist", "<plist><dict/></plist>"));
  lab.addProfile(app, "org.example.a");
  lab.sign(app, entitlements("org.example.a"));
  CHECK_EQ(lab.run({"-v", app}).exitCode, 0);
  const ut::RunResult result = lab.check(app);
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, extension + ": ");
}

TEST("--check-profiles wants a device that all profiles have") {
  Lab lab;
  const std::string app = makeBundle(ut::tmpDir() + "/A.app", "org.example.a",
                                     "arm64-ios");
  const std::string extension = app + "/PlugIns/E.appex";
  makeBundle(extension, "org.example.a.e", "arm64-ios");
  lab.addProfile(extension, "org.example.a.e");
  lab.sign(extension, entitlements("org.example.a.e"));
  lab.addProfile(app, "org.example.a");
  lab.sign(app, entitlements("org.example.a"));
  CHECK_EQ(lab.check(app).exitCode, 0);

  // mkprofile.py adds devices, so that this profile is made without "D1".
  const std::string other = harness::makeProfile(
      lab.pki, "other",
      {"--app-id", "org.example.a.e", "--certificate",
       lab.pki + "/development.pem", "--development", "--device", "D2"});
  std::string data;
  REQUIRE(ut::readFile(other, data));
  REQUIRE(ut::writeFile(extension + "/embedded.mobileprovision", data));
  lab.sign(extension, entitlements("org.example.a.e"));
  lab.sign(app, entitlements("org.example.a"));
  const ut::RunResult result = lab.check(app);
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, extension + ": the profile \"Test profile for "
                                   "org.example.a.e\" has no device in common "
                                   "with the others\n");
}

TEST("--check-profiles checks the pair of an App Clip and its app") {
  Lab lab;
  const std::string app = makeBundle(ut::tmpDir() + "/A.app", "org.example.a",
                                     "arm64-ios");
  const std::string clip = app + "/AppClips/C.app";
  const std::string parents =
      "com.apple.developer.parent-application-identifiers";
  const std::string clips =
      "com.apple.developer.associated-appclip-app-identifiers";
  makeBundle(clip, "org.example.a.Clip", "arm64-ios");

  const auto build = [&](const std::string &parent,
                         const std::string &associated) {
    lab.addProfile(clip, "org.example.a.Clip",
                   {"--entitlement", parents + "=" + parent + ","});
    plist::Value wanted = entitlements("org.example.a.Clip");
    wanted.set(parents, strings({parent}));
    lab.sign(clip, wanted);
    lab.addProfile(app, "org.example.a",
                   {"--entitlement", clips + "=" + associated + ","});
    wanted = entitlements("org.example.a");
    wanted.set(clips, strings({associated}));
    lab.sign(app, wanted);
  };

  build("TEAM123456.org.example.a", "TEAM123456.org.example.a.Clip");
  ut::RunResult result = lab.check(app);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);

  build("TEAM123456.org.example.b", "TEAM123456.org.example.a.Other");
  result = lab.check(app);
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err,
                 clip + ": arm64: the " + parents +
                     " entitlement does not name TEAM123456.org.example.a "
                     "and nothing else\n");
  CHECK_CONTAINS(result.err,
                 "entitlement of the app does not name "
                 "TEAM123456.org.example.a.Clip\n");
}

TEST("--check-profiles checks each architecture") {
  Lab lab;
  const std::string app = makeBundle(ut::tmpDir() + "/M.app", "org.example.m",
                                     "arm64-exe");
  lab.addProfile(app, "org.example.m");
  const std::string program = app + "/Contents/MacOS/M";
  std::vector<util::Bytes> slices;

  for (const char *fixture : {"x86_64-exe", "arm64-exe"}) {
    REQUIRE(ut::writeFile(program,
                          util::toString(harness::readMachO(fixture)), 0755));
    plist::Value wanted = macEntitlements("org.example.m");

    if (std::string(fixture) == "arm64-exe")
      wanted.set("aps-environment", plist::makeString("production"));

    lab.sign(app, wanted);
    util::Bytes data;
    REQUIRE(util::readFile(program, data));
    slices.push_back(data);
  }

  macho::Container container;
  container.fat = true;

  for (const uint32_t cpu : {0x01000007u, 0x0100000cu}) {
    macho::Slice slice;
    slice.cpuType = cpu;
    slice.cpuSubtype = cpu == 0x01000007u ? 3 : 0;
    container.slices.push_back(slice);
  }

  REQUIRE(util::writeFile(program, macho::assemble(container, slices)));
  const ut::RunResult result = lab.check(app);
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, app + ": arm64: ");
  CHECK_CONTAINS(result.err, "aps-environment");
  CHECK_NOT_CONTAINS(result.err, "x86_64");
}

TEST("--check-profiles does not replace broken DER entitlements by the XML") {
  Lab lab;
  const std::string app = makeBundle(ut::tmpDir() + "/M.app", "org.example.m",
                                     "arm64-exe");
  plist::Value sandbox = plist::makeDict();
  sandbox.set("com.apple.security.app-sandbox", plist::makeBoolean(true));
  lab.sign(app, sandbox, "-");

  const std::string program = app + "/Contents/MacOS/M";
  std::string data;
  REQUIRE(ut::readFile(program, data));
  const size_t start = data.find(std::string("\xfa\xde\x71\x72", 4));
  REQUIRE(start != std::string::npos);
  const size_t size = static_cast<uint8_t>(data[start + 7]);
  const util::Bytes old =
      crypto::hash(crypto::SHA256, data.data() + start, size);
  data[start + 8] = '\x01';
  const util::Bytes changed =
      crypto::hash(crypto::SHA256, data.data() + start, size);
  const size_t slot = data.find(util::toString(old));
  REQUIRE(slot != std::string::npos);
  data.replace(slot, changed.size(), util::toString(changed));
  REQUIRE(ut::writeFile(program, data, 0755));

  CHECK_EQ(lab.run({"-v", app}).exitCode, 0);
  const ut::RunResult result = lab.check(app);
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": arm64: the entitlements cannot be read\n");
}

TEST("--check-profiles checks single programs") {
  Lab lab;
  const std::string app = makeBundle(ut::tmpDir() + "/M.app", "org.example.m",
                                     "arm64-exe");
  const std::string helper = app + "/Contents/Helpers/tool";
  REQUIRE(ut::makeDirs(app + "/Contents/Helpers"));
  REQUIRE(ut::writeFile(helper,
                        util::toString(harness::readMachO("arm64-exe")), 0755));
  plist::Value restricted = plist::makeDict();
  restricted.set("aps-environment", plist::makeString("production"));
  lab.sign(helper, restricted);
  lab.sign(app, plist::makeDict());
  const ut::RunResult result = lab.check(app);
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, helper + ": arm64: the entitlements need a "
                                "provisioning profile, which a single program "
                                "cannot have\n");
}

TEST("--check-profiles does not cover system extensions") {
  Lab lab;
  const std::string app = makeBundle(ut::tmpDir() + "/M.app", "org.example.m",
                                     "arm64-exe");
  const std::string extension =
      app + "/Contents/Library/SystemExtensions/E.systemextension";
  makeBundle(extension, "org.example.m.e", "arm64-exe");
  lab.sign(extension, plist::makeDict());
  lab.sign(app, plist::makeDict());
  const ut::RunResult result = lab.check(app);
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, extension + ": system extensions are not covered by "
                                   "--check-profiles\n");
}

TEST("--check-profiles runs after the check of the signature") {
  Lab lab;
  const std::string app = makeApp(lab);
  const std::string other = makeApp(lab, "B");
  REQUIRE(ut::writeFile(app + "/embedded.mobileprovision", "changed\n"));
  ut::RunResult result = lab.check(app);
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": a sealed resource is missing or invalid\n");

  // Without the option, a wrong profile does not matter.
  lab.sign(app, entitlements("org.example.a"));
  CHECK_EQ(lab.run({"-v", app}).exitCode, 0);
  CHECK_EQ(lab.check(app).exitCode, 1);

  // A requirement that fails keeps its status.
  result = lab.check(app, {"-v", "-R=identifier \"x\""});
  CHECK_EQ(result.exitCode, 3);
  CHECK_NOT_CONTAINS(result.err, "profile");

  result = lab.run({"-v", "--check-profiles", app, other});
  CHECK_EQ(result.exitCode, 1);
  CHECK_NOT_CONTAINS(result.err, other);
  result = lab.run({"-vv", "--continue", "--check-profiles", app, other});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, other + ": profile \"");
}

TEST("the program trusts only Apple's roots for profiles") {
  Lab lab;
  const std::string app = makeApp(lab);
  std::vector<std::string> command = {
      ut::executableDir() + "/codesign-apple-trust", "-v", "--check-profiles",
      app};
  const ut::RunResult result = ut::runProcess(
      command,
      {"PATH=/usr/bin:/bin",
       "CODESIGN_TEST_PROFILE_ROOT=" + lab.pki + "/root.der"});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, app + ": the profile is not valid: ");
}

TEST("--check-profiles is an option of verification of bundles") {
  Lab lab;
  const std::string app = makeApp(lab);

  for (const std::vector<std::string> &args :
       {std::vector<std::string>{"-s", "-", "--check-profiles", app},
        {"-d", "--check-profiles", app},
        {"--check-profiles", app},
        {"-v", "--detached", app + "/x", "--check-profiles", app},
        {"-v", "--ignore-resources", "--check-profiles", app},
        {"-v", "--check-profiles=1", app}}) {
    const ut::RunResult result = lab.run(args);
    CHECK_EQ(result.exitCode, 2);
  }

  const std::string program = harness::copyMachO("arm64-exe", "tool");
  lab.sign(program, plist::makeDict());
  const ut::RunResult result = lab.check(program);
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, program + ": --check-profiles needs a bundle\n");
}
