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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include <string>
#include <vector>

#include "common/base/util/file.h"
#include "extract/find-installed.h"
#include "harness/tool.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

#ifndef _WIN32
#include <unistd.h>
#endif

namespace {

using harness::filesIn;
using harness::freshDirectory;

extract::SearchLocations locationsIn(const std::string &name) {
  extract::SearchLocations locations;
  locations.root = ut::tmpDir() + "/" + name;
  ut::removeAll(locations.root);
  REQUIRE(ut::makeDirs(locations.root));
  return locations;
}

std::string versionPlist(const std::string &version) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
         "<plist version=\"1.0\"><dict>\n"
         "<key>CFBundleShortVersionString</key><string>" + version +
         "</string>\n<key>ProjectName</key><string>IDEFrameworks</string>\n"
         "</dict></plist>\n";
}

// An Xcode in /Applications with the macOS SDK of the version.
std::string makeApp(const extract::SearchLocations &locations,
                    const std::string &name, const std::string &version) {
  const std::string app = locations.root + "/Applications/" + name;
  const std::string sdk = app + "/Contents/Developer/Platforms/"
                                "MacOSX.platform/Developer/SDKs/MacOSX" +
                          version + ".sdk";
  REQUIRE(ut::writeFile(sdk + "/usr/include/stdio.h", "xcode " + name));
  REQUIRE(ut::writeFile(app + "/Contents/version.plist",
                        versionPlist(version)));
  return app;
}

std::string makeTools(const extract::SearchLocations &locations) {
  const std::string tools =
      locations.root + "/Library/Developer/CommandLineTools";
  REQUIRE(ut::writeFile(tools + "/SDKs/MacOSX14.sdk/usr/include/stdio.h",
                        "tools"));
  REQUIRE(ut::writeFile(
      locations.root + "/var/db/receipts/"
                       "com.apple.pkg.CLTools_Executables.plist",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<plist version=\"1.0\"><dict><key>PackageVersion</key>"
      "<string>16.4.0.0.1.1747106510</string></dict></plist>\n"));
  return tools;
}

#ifndef _WIN32
void selectXcode(const extract::SearchLocations &locations,
                 const std::string &target) {
  REQUIRE(ut::makeDirs(locations.root + "/var/db"));
  REQUIRE(ut::makeSymlink(target,
                          locations.root + "/var/db/xcode_select_link"));
}
#endif

// What was chosen, as the name of the tarball that it gives.
std::string chosenSdk(const std::string &name,
                      const extract::SearchLocations &locations,
                      std::string &message) {
  const std::string dir = freshDirectory(name);
  const harness::Result result =
      harness::runToolSearching({"-o", dir}, locations);
  message = result.err;
  const std::vector<std::string> files = filesIn(dir);
  return result.status == 0 && files.size() == 1 ? files[0] : "";
}

} // unnamed namespace

TEST("the newest Xcode is taken, by the numbers of the version") {
  extract::SearchLocations locations = locationsIn("find-newest");
  makeApp(locations, "Xcode.app", "16.4");
  makeApp(locations, "Xcode_16.10.app", "16.10");
  makeApp(locations, "Xcode_15.app", "15.0");
  makeApp(locations, "Preview.app", "99.0");
  makeTools(locations);
  extract::Found found;
  std::string error;
  REQUIRE(extract::findInstalled(locations, found, error));
  CHECK_EQ(found.chosen.name, "Xcode_16.10.app");
  CHECK_EQ(found.chosen.version, "16.10");
  CHECK_EQ(found.chosen.display, "/Applications/Xcode_16.10.app");
  CHECK_EQ(found.reason, "the newest Xcode in /Applications");
  CHECK_EQ(found.others.size(), 3u);
  CHECK_EQ(found.others[0].name, "Xcode.app");
  CHECK_EQ(found.others[1].name, "Xcode_15.app");
  CHECK_EQ(found.others[2].name, "Command Line Tools");
  CHECK_EQ(found.others[2].version, "16.4.0.0.1.1747106510");
  CHECK(found.others[2].tools);

  std::string message;
  CHECK_EQ(chosenSdk("find-newest-out", locations, message),
           "MacOSX16.10.sdk.tar.xz");
  CHECK_CONTAINS(message, "Using /Applications/Xcode_16.10.app (Xcode 16.10, "
                          "the newest Xcode in /Applications)");
  CHECK_CONTAINS(message, "Also installed: /Applications/Xcode.app (16.4), "
                          "/Applications/Xcode_15.app (15.0), "
                          "/Library/Developer/CommandLineTools "
                          "(16.4.0.0.1.1747106510); pass its path to use "
                          "another one");
}

TEST("a beta is taken only if there is nothing else") {
  extract::SearchLocations locations = locationsIn("find-beta");
  makeApp(locations, "Xcode-beta.app", "27.4");
  makeApp(locations, "Xcode.app", "16.4");
  extract::Found found;
  std::string error;
  REQUIRE(extract::findInstalled(locations, found, error));
  CHECK_EQ(found.chosen.name, "Xcode.app");
  CHECK_EQ(found.others.size(), 1u);
  CHECK_EQ(found.others[0].name, "Xcode-beta.app");
  CHECK(found.others[0].beta);

  locations = locationsIn("find-beta-only");
  makeApp(locations, "Xcode-beta.app", "27.4");
  makeApp(locations, "Xcode-beta 2.app", "27.5");
  makeTools(locations);
  REQUIRE(extract::findInstalled(locations, found, error));
  CHECK_EQ(found.chosen.name, "Xcode-beta 2.app");
}

TEST("the Command Line Tools are taken if there is no Xcode") {
  extract::SearchLocations locations = locationsIn("find-tools");
  makeTools(locations);
  REQUIRE(ut::makeDirs(locations.root + "/Applications/Xcode.app/Contents"));
  extract::Found found;
  std::string error;
  REQUIRE(extract::findInstalled(locations, found, error));
  CHECK(found.chosen.tools);
  CHECK_EQ(found.chosen.display, "/Library/Developer/CommandLineTools");
  CHECK(found.others.empty());
  std::string message;
  CHECK_EQ(chosenSdk("find-tools-out", locations, message),
           "MacOSX14.sdk.tar.xz");
  CHECK_CONTAINS(message,
                 "Using /Library/Developer/CommandLineTools (Command Line "
                 "Tools, no Xcode is installed)");
  CHECK_NOT_CONTAINS(message, "Also installed");
}

TEST("nothing installed is an error that says what to do") {
  extract::SearchLocations locations = locationsIn("find-nothing");
  extract::Found found;
  std::string error;
  CHECK(!extract::findInstalled(locations, found, error));
  CHECK_CONTAINS(error, "no Xcode in /Applications and no Command Line Tools");
  const harness::Result result =
      harness::runToolSearching({"-o", freshDirectory("find-nothing-out")},
                                locations);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "xc-sdk-gen: no Xcode in /Applications");
}

#ifndef _WIN32

TEST("the Xcode of xcode-select wins over a newer one") {
  extract::SearchLocations locations = locationsIn("find-select");
  makeApp(locations, "Xcode.app", "16.4");
  makeApp(locations, "Xcode_16.10.app", "16.10");
  makeTools(locations);
  selectXcode(locations, "/Applications/Xcode.app/Contents/Developer");
  extract::Found found;
  std::string error;
  REQUIRE(extract::findInstalled(locations, found, error));
  CHECK_EQ(found.chosen.name, "Xcode.app");
  CHECK_EQ(found.reason, "xcode-select");
  CHECK_EQ(found.chosen.path, locations.root + "/Applications/Xcode.app");
  CHECK_EQ(found.others.size(), 2u);
  CHECK_EQ(found.others[0].name, "Xcode_16.10.app");

  std::string message;
  CHECK_EQ(chosenSdk("find-select-out", locations, message),
           "MacOSX16.4.sdk.tar.xz");
}

TEST("xcode-select set to the Command Line Tools or to nothing is ignored") {
  extract::SearchLocations locations = locationsIn("find-select-tools");
  makeApp(locations, "Xcode.app", "16.4");
  makeTools(locations);
  selectXcode(locations, "/Library/Developer/CommandLineTools");
  extract::Found found;
  std::string error;
  REQUIRE(extract::findInstalled(locations, found, error));
  CHECK_EQ(found.chosen.name, "Xcode.app");
  CHECK_EQ(found.reason, "the newest Xcode in /Applications");

  ut::removeAll(locations.root + "/var/db/xcode_select_link");
  selectXcode(locations, "/Applications/Gone.app/Contents/Developer");
  REQUIRE(extract::findInstalled(locations, found, error));
  CHECK_EQ(found.chosen.name, "Xcode.app");
}

TEST("a link in /Applications is one installation") {
  extract::SearchLocations locations = locationsIn("find-alias");
  makeApp(locations, "Xcode_16.4.app", "16.4");
  REQUIRE(ut::makeSymlink("Xcode_16.4.app",
                          locations.root + "/Applications/Xcode.app"));
  extract::Found found;
  std::string error;
  REQUIRE(extract::findInstalled(locations, found, error));
  CHECK(found.others.empty());
}

#endif

TEST("DEVELOPER_DIR is an explicit choice of an Xcode or of the tools") {
  extract::SearchLocations locations = locationsIn("find-env");
  makeApp(locations, "Xcode_16.10.app", "16.10");
  const std::string older = makeApp(locations, "Xcode.app", "16.4");
  const std::string tools = makeTools(locations);
  extract::Found found;
  std::string error;
  locations.hasDeveloperDir = true;
  locations.developerDir = older + "/Contents/Developer";
  REQUIRE(extract::findInstalled(locations, found, error));
  CHECK_EQ(found.chosen.name, "Xcode.app");
  CHECK_EQ(found.chosen.version, "16.4");
  CHECK_EQ(found.reason, "DEVELOPER_DIR");
  CHECK_EQ(found.others.size(), 2u);
  CHECK_EQ(found.others[0].name, "Xcode_16.10.app");
  CHECK_EQ(found.others[1].name, "Command Line Tools");

  locations.developerDir = tools;
  REQUIRE(extract::findInstalled(locations, found, error));
  CHECK(found.chosen.tools);
  CHECK_EQ(found.reason, "DEVELOPER_DIR");
  CHECK_EQ(found.others.size(), 2u);
  std::string message;
  CHECK_EQ(chosenSdk("find-env-out", locations, message),
           "MacOSX14.sdk.tar.xz");

  locations.developerDir = locations.root + "/Applications/Nothing.app";
  CHECK(!extract::findInstalled(locations, found, error));
  CHECK_CONTAINS(error, "DEVELOPER_DIR=" + locations.developerDir +
                            " is not an Xcode");
  const harness::Result result = harness::runToolSearching(
      {"-o", freshDirectory("find-env-bad")}, locations);
  CHECK_EQ(result.status, 1);
}

TEST("an input on the command line is used without a search") {
  extract::SearchLocations locations = locationsIn("find-explicit");
  makeApp(locations, "Xcode_16.10.app", "16.10");
  const std::string older = makeApp(locations, "Xcode.app", "16.4");
  const std::string dir = freshDirectory("find-explicit-out");
  const harness::Result result =
      harness::runToolSearching({"-o", dir, older}, locations);
  CHECK_EQ(result.status, 0);
  CHECK_NOT_CONTAINS(result.err, "Using /");
  CHECK(filesIn(dir) == std::vector<std::string>{"MacOSX16.4.sdk.tar.xz"});
}

TEST("no input is an error where the program does not search") {
  const harness::Result result = harness::runTool({"-l"});
  CHECK_EQ(result.status, 2);
  CHECK_CONTAINS(result.err, "no input file");
}

TEST("the version compares as numbers") {
  extract::SearchLocations locations = locationsIn("find-versions");
  makeApp(locations, "Xcode_a.app", "9.4.1");
  makeApp(locations, "Xcode_b.app", "9.10");
  makeApp(locations, "Xcode_c.app", "");
  extract::Found found;
  std::string error;
  REQUIRE(extract::findInstalled(locations, found, error));
  CHECK_EQ(found.chosen.name, "Xcode_b.app");
  CHECK_EQ(found.others[0].name, "Xcode_a.app");
  CHECK_EQ(found.others[1].name, "Xcode_c.app");
}
