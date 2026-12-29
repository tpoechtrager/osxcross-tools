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

// An iOS app with a watch app (tests/projects/watch-app). The SDKs of the
// targets are those of Xcode 27.3 for such a project.

#include <pwd.h>
#include <string>
#include <unistd.h>
#include <vector>

#include "harness/program.h"
#include "harness/sdk.h"
#include "harness/toolchain.h"
#include "common/base/util/file.h"
#include "common/tests/harness/macho-fixtures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult runIn(const std::string &dir, std::vector<std::string> args) {
  const std::string bin = harness::makeFakeToolchain();
  // An archive gives the products to the user.
  const struct passwd *user = getpwuid(getuid());
  REQUIRE(user);
  return harness::runProgram(
      args, dir,
      {"PATH=" + bin + ":/usr/bin:/bin", std::string("USER=") + user->pw_name});
}

} // unnamed namespace

TEST("an archive of an app with a watch app") {
  const std::string dir = harness::copyProject("watch-app");
  const std::string archive = ut::tmpDir() + "/A.xcarchive";
  const ut::RunResult result =
      runIn(dir, {"-scheme", "Host", "-destination", "generic/platform=iOS",
                  "-derivedDataPath", ut::tmpDir() + "/dd", "-archivePath",
                  archive, "CODE_SIGNING_ALLOWED=NO", "archive"});
  CHECK_EQ(result.exitCode, 0);

  const std::string app = archive + "/Products/Applications/Host.app";
  CHECK(ut::pathExists(app + "/Host"));
  CHECK(ut::pathExists(app + "/Watch/Watch.app/Watch"));
  CHECK(ut::pathExists(app + "/Watch/Watch.app/Info.plist"));
  // The watch app is not installed by itself.
  CHECK(!ut::pathExists(archive + "/Products/Applications/Watch.app"));

  std::string plist;
  REQUIRE(ut::readFile(app + "/Watch/Watch.app/Info.plist", plist));
  CHECK_CONTAINS(plist, "MinimumOSVersion~ipad");

  const std::string log = harness::readToolLog("clang");
  CHECK_CONTAINS(log, "arm64_32-apple-watchos10.0");
  CHECK_CONTAINS(log, "arm64-apple-watchos10.0");
  CHECK_CONTAINS(log, "arm64-apple-ios17.0");
  CHECK_NOT_CONTAINS(log, "arm64_32-apple-ios");
}

TEST("a library for the iOS and the watch app is an error") {
  const std::string dir = harness::copyProject("watch-app");
  const ut::RunResult result =
      runIn(dir, {"-scheme", "Both", "-destination", "generic/platform=iOS",
                  "-derivedDataPath", ut::tmpDir() + "/dd", "-dry-run"});
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.err,
                 "target 'Common' is built for iphoneos and cannot be used by "
                 "the targets for watchos that depend on it.");
}

namespace {

// The programs of Apple's, as far as the build reads them.
void writeStubs(const std::string &dir, const std::string &watch) {
  const std::string container = dir + "/Messages/MessagesApplicationStub";
  const util::Bytes phone = harness::readMachO("arm64-ios");
  REQUIRE(ut::writeFile(container, util::toString(phone), 0755));
  const util::Bytes wk = harness::readMachO(watch);
  REQUIRE(ut::writeFile(harness::fakeSDKPath("watchos") +
                            "/Library/Application Support/WatchKit/WK",
                        util::toString(wk), 0755));
}

void appendBigEndian(std::string &out, uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8)
    out += static_cast<char>(value >> shift);
}

// A universal file of thin little-endian programs for iOS.
std::string makeUniversal(const std::vector<std::string> &names) {
  std::string header;
  std::string slices;
  appendBigEndian(header, 0xcafebabe);
  appendBigEndian(header, static_cast<uint32_t>(names.size()));

  for (size_t i = 0; i < names.size(); ++i) {
    const std::string data = util::toString(harness::readMachO(names[i]));
    const uint32_t offset = static_cast<uint32_t>(0x10000 * (i + 1));

    for (size_t at : {4, 8}) { // the CPU type and subtype
      uint32_t value = 0;

      for (int byte = 3; byte >= 0; --byte)
        value = value << 8 | static_cast<uint8_t>(data[at + byte]);

      appendBigEndian(header, value);
    }

    appendBigEndian(header, offset);
    appendBigEndian(header, static_cast<uint32_t>(data.size()));
    appendBigEndian(header, 14); // 16 KiB alignment
    slices.resize(0x10000 * i, '\0');
    slices += data;
  }

  header.resize(0x10000, '\0');
  return header + slices;
}

std::vector<std::string> archiveOnly(const std::string &archive) {
  return {"-scheme", "WatchApp", "-destination", "generic/platform=watchOS",
          "-derivedDataPath", ut::tmpDir() + "/dd", "-archivePath", archive,
          "CODE_SIGNING_ALLOWED=NO", "archive"};
}

} // unnamed namespace

TEST("an archive of a watch-only app of watchOS 2") {
  const std::string dir = harness::copyProject("watchkit-app");
  writeStubs(dir, "arm64_32-exe");
  const std::string archive = ut::tmpDir() + "/A.xcarchive";
  const ut::RunResult result = runIn(dir, archiveOnly(archive));

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  const std::string app = archive + "/Products/Applications/Only.app";
  const std::string watch = app + "/Watch/WatchApp.app";
  CHECK(ut::pathExists(app + "/Only"));
  CHECK(ut::pathExists(watch + "/WatchApp"));
  CHECK(ut::pathExists(watch + "/_WatchKitStub/WK"));
  CHECK(ut::pathExists(watch + "/PlugIns/Ext.appex/Ext"));
  CHECK(ut::pathExists(archive + "/WatchKitSupport2/WK"));

  // The programs of Apple's are copied as they are.
  std::string program;
  REQUIRE(ut::readFile(app + "/Only", program));
  CHECK(program == util::toString(harness::readMachO("arm64-ios")));
  REQUIRE(ut::readFile(watch + "/WatchApp", program));
  CHECK(program == util::toString(harness::readMachO("arm64_32-exe")));

  std::string plist;
  REQUIRE(ut::readFile(app + "/Info.plist", plist));
  CHECK_CONTAINS(plist, "ITSWatchOnlyContainer");
  CHECK_CONTAINS(plist, "LSApplicationLaunchProhibited");
  REQUIRE(ut::readFile(watch + "/Info.plist", plist));
  CHECK_CONTAINS(plist, "WKWatchKitApp");

  const std::string log = harness::readToolLog("clang");
  CHECK_CONTAINS(log, " -e _WKExtensionMain ");
  CHECK_CONTAINS(log, " -framework WatchKit ");
  CHECK(log.find("WKExtensionMainLegacy") == std::string::npos);
}

TEST("a watch app of watchOS 2 without the program of the SDK") {
  const std::string dir = harness::copyProject("watchkit-app");
  writeStubs(dir, "arm64_32-exe");
  REQUIRE(util::removeTree(harness::fakeSDKPath("watchos") + "/Library"));
  const ut::RunResult result =
      runIn(dir, archiveOnly(ut::tmpDir() + "/A.xcarchive"));
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out + result.err,
                 "WatchKit/WK' for the product does not exist. "
                 "PRODUCT_BINARY_SOURCE_PATH names it");
  CHECK(!ut::pathExists(ut::tmpDir() + "/dd/Build/Products"));
}

TEST("the program of a watch app of watchOS 2 has to fit it") {
  const std::string dir = harness::copyProject("watchkit-app");
  const std::string archive = ut::tmpDir() + "/A.xcarchive";

  writeStubs(dir, "arm64-ios");
  ut::RunResult result = runIn(dir, archiveOnly(archive));
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out + result.err, "has no architecture arm64_32");

  writeStubs(dir, "arm64-ios");
  result = runIn(dir, {"-scheme", "WatchApp", "-destination",
                       "generic/platform=watchOS", "-derivedDataPath",
                       ut::tmpDir() + "/dd", "CODE_SIGNING_ALLOWED=NO",
                       "ARCHS=arm64"});
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out + result.err, "is for iOS, not for watchOS");
}

TEST("watch-only apps of watchOS 2 have the keys that Xcode asks for") {
  const std::string dir = harness::copyProject("watchkit-app");
  writeStubs(dir, "arm64_32-exe");
  const std::string file = dir + "/Ext-Info.plist";
  std::string plist;
  REQUIRE(ut::readFile(file, plist));
  const std::string key = "<key>WKWatchOnly</key><true/>";
  REQUIRE(plist.find(key) != std::string::npos);
  plist.erase(plist.find(key), key.size());
  REQUIRE(ut::writeFile(file, plist));
  const ut::RunResult result =
      runIn(dir, archiveOnly(ut::tmpDir() + "/A.xcarchive"));
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out + result.err,
                 "The WKWatchOnly key must be present");
}

TEST("watchOS 2 watch apps end with watchOS 9.2") {
  const std::string dir = harness::copyProject("watchkit-app");
  writeStubs(dir, "arm64_32-exe");
  std::vector<std::string> args =
      archiveOnly(ut::tmpDir() + "/A.xcarchive");
  args.push_back("WATCHOS_DEPLOYMENT_TARGET=9.2");
  const ut::RunResult result = runIn(dir, args);
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out + result.err, "deprecated product type "
                             "'com.apple.product-type.watchkit2-extension'");
}

TEST("watch apps up to watchOS 5 link the old main function") {
  const std::string dir = harness::copyProject("watchkit-app");
  writeStubs(dir, "arm64_32-exe");
  std::vector<std::string> args =
      archiveOnly(ut::tmpDir() + "/A.xcarchive");
  args.push_back("WATCHOS_DEPLOYMENT_TARGET=5.0");
  const ut::RunResult result = runIn(dir, args);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(harness::readToolLog("clang"), " -lWKExtensionMainLegacy ");
}

TEST("a universal program of Apple's is thinned, a changed one is copied") {
  const std::string dir = harness::copyProject("watchkit-app");
  writeStubs(dir, "arm64_32-exe");
  const std::string stub = dir + "/Messages/MessagesApplicationStub";
  const std::vector<std::string> args = {
      "-scheme", "WatchApp", "-destination", "generic/platform=watchOS",
      "-derivedDataPath", ut::tmpDir() + "/dd", "CODE_SIGNING_ALLOWED=NO"};
  const std::string app =
      ut::tmpDir() + "/dd/Build/Products/Debug-iphoneos/Only.app/Only";

  ut::RunResult result = runIn(dir, args);

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  std::string first;
  REQUIRE(ut::readFile(app, first));
  const std::string changed = first + std::string(16, '\0');
  REQUIRE(ut::writeFile(stub, changed, 0755));
  result = runIn(dir, args);

  if (result.exitCode != 0)
    FAIL(result.out.substr(result.out.find("error:")) + result.err);

  std::string second;
  REQUIRE(ut::readFile(app, second));
  CHECK(second == changed);

  REQUIRE(ut::writeFile(
      stub, makeUniversal({"armv7-versionmin", "arm64-ios"}), 0755));
  result = runIn(dir, args);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, " -extract arm64\n");
}

TEST("an iOS app has to be the companion that its watch app names") {
  const std::string dir = harness::copyProject("watchkit-app");
  writeStubs(dir, "arm64_32-exe");
  const std::string file = dir + "/watchkit-app.xcodeproj/project.pbxproj";
  std::string project;
  REQUIRE(ut::readFile(file, project));
  const std::string type = ".application.watchapp2-container\"";
  REQUIRE(project.find(type) != std::string::npos);
  project.replace(project.find(type), type.size(), ".application\"");
  REQUIRE(ut::writeFile(file, project));
  const ut::RunResult result =
      runIn(dir, archiveOnly(ut::tmpDir() + "/A.xcarchive"));
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.out + result.err,
                 "The value of WKCompanionAppBundleIdentifier in your "
                 "WatchKit app's Info.plist \"\" does not match");
}
