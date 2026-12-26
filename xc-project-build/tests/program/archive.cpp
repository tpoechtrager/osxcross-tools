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


// The action archive. The layout and Info.plist of the archive are those of
// Xcode 27.3 for these projects.

#include <string>
#include <vector>

#include <pwd.h>
#include <unistd.h>

#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// INSTALL_OWNER is $(USER), and only the user itself can be given the files.
std::string getUserEntry() {
  const struct passwd *user = getpwuid(getuid());
  REQUIRE(user);
  return std::string("USER=") + user->pw_name;
}

ut::RunResult runIn(const std::string &dir,
                    const std::vector<std::string> &args) {
  return harness::runProgram(
      args, dir, {"PATH=" + harness::makeFakeToolchain() + ":/usr/bin:/bin",
       getUserEntry()});
}

ut::RunResult archive(const std::string &dir, const std::string &scheme) {
  return runIn(dir, {"-scheme", scheme, "-derivedDataPath", dir + "/dd",
                     "-archivePath", dir + "/A", "archive"});
}

plist::Value readInfo(const std::string &path) {
  std::string text;
  plist::Value info;
  REQUIRE(ut::readFile(path, text));
  REQUIRE(plist::parse(text, info));
  return info;
}

} // unnamed namespace

TEST("archive writes the products and dSYMs of an app") {
  const std::string dir = harness::copyProject("app");
  const ut::RunResult result = archive(dir, "app");
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "** ARCHIVE SUCCEEDED **");
  const std::string archived = dir + "/A.xcarchive";
  CHECK(util::isRegularFile(
      archived + "/Products/Applications/app.app/Contents/MacOS/app"));
  CHECK(util::isDirectory(archived + "/dSYMs/app.app.dSYM"));
  CHECK(util::isDirectory(dir + "/dd/Build/Intermediates.noindex/"
                                "ArchiveIntermediates/app/"
                                "InstallationBuildProductsLocation"));

  const plist::Value info = readInfo(archived + "/Info.plist");
  CHECK_EQ(info["ArchiveVersion"].string, "2");
  CHECK_EQ(info["CreationDate"].type, plist::Value::DATE);
  CHECK_EQ(info["Name"].string, "app");
  CHECK_EQ(info["SchemeName"].string, "app");
  const plist::Value app = info["ApplicationProperties"];
  CHECK_EQ(app["ApplicationPath"].string, "Applications/app.app");
  CHECK_EQ(app["CFBundleIdentifier"].string, "org.example.app");
  CHECK_EQ(app["SigningIdentity"].string, "");
  CHECK_EQ(app["Team"].string, "");
}

TEST("the settings of an archive have ACTION=install") {
  const std::string dir = harness::copyProject("tool");
  CHECK_EQ(runIn(dir, {"-scheme", "tool", "-derivedDataPath", dir + "/dd",
                       "-archivePath", dir + "/A", "archive",
                       "OTHER_CFLAGS=-DACTION=$(ACTION)"})
               .exitCode,
           0);
  CHECK_CONTAINS(harness::readToolLog("clang"), " -DACTION=install ");
}

TEST("an archive with more than one app has no ApplicationProperties") {
  // App, and the header of Util in usr/local/include.
  const std::string dir = harness::copyProject("multi-target");
  CHECK_EQ(archive(dir, "App").exitCode, 0);
  const std::string archived = dir + "/A.xcarchive";
  CHECK(util::isRegularFile(archived + "/Products/usr/local/include/util.h"));
  CHECK(util::isDirectory(archived + "/dSYMs/Core.framework.dSYM"));
  CHECK_EQ(readInfo(archived + "/Info.plist")["ApplicationProperties"].type,
           plist::Value::NONE);
}

TEST("archive replaces an archive, but not another directory") {
  const std::string dir = harness::copyProject("tool");
  CHECK_EQ(archive(dir, "tool").exitCode, 0);
  REQUIRE(ut::writeFile(dir + "/A.xcarchive/old", "", 0644));
  // A file in the DSTROOT of the last archive does not get into this one.
  const std::string dstroot = dir + "/dd/Build/Intermediates.noindex/"
                                    "ArchiveIntermediates/tool/"
                                    "InstallationBuildProductsLocation";
  REQUIRE(ut::writeFile(dstroot + "/stale", "", 0644));
  CHECK_EQ(archive(dir, "tool").exitCode, 0);
  CHECK(!util::pathExists(dir + "/A.xcarchive/old"));
  CHECK(!util::pathExists(dir + "/A.xcarchive/Products/stale"));

  REQUIRE(util::removeTree(dir + "/A.xcarchive"));
  REQUIRE(util::makeDirectories(dir + "/A.xcarchive"));
  REQUIRE(ut::writeFile(dir + "/A.xcarchive/keep", "", 0644));
  const ut::RunResult result = archive(dir, "tool");
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.err, "is not an archive");
  CHECK(util::isRegularFile(dir + "/A.xcarchive/keep"));
}

TEST("-archivePath and archive need a scheme") {
  const std::string dir = harness::copyProject("tool");
  const ut::RunResult result =
      runIn(dir, {"-target", "tool", "-archivePath", "A", "archive"});
  CHECK_EQ(result.exitCode, 64);
  CHECK_CONTAINS(result.err,
                 "xcodebuild: error: The flag -scheme is required when "
                 "specifying -archivePath but not -exportArchive.");
  CHECK_EQ(runIn(dir, {"-target", "tool", "archive"}).exitCode, 64);
}
