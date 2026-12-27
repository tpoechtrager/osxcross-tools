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

#include "exporting/archive.h"

#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>

#include "harness/archive.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("an archive with an app") {
  const std::string path = harness::writeArchive();
  exporting::Archive archive;
  std::string error;
  REQUIRE(exporting::openArchive(path, archive, error));
  CHECK_EQ(archive.info.bundleID, "org.example.a");
  CHECK_EQ(archive.info.sdkPlatform, "iphoneos");
  CHECK_EQ(archive.info.build, "7");
  CHECK_EQ(archive.team, "TEAM123456");
  CHECK_EQ(archive.scheme, "A");
  CHECK_EQ(archive.relative, "Applications/A.app");
  CHECK(!archive.info.macOS);
  CHECK(archive.info.archs == std::vector<std::string>(1, "arm64"));
}

TEST("archives that cannot be exported") {
  exporting::Archive archive;
  std::string error;
  CHECK(!exporting::openArchive(ut::tmpDir() + "/none", archive, error));
  CHECK_CONTAINS(error, "archive not found at path");
  CHECK(!exporting::openArchive(ut::tmpDir(), archive, error));
  CHECK_CONTAINS(error, "is malformed");

  // A simulator app.
  std::string path = harness::writeArchive("arm64-iossim");
  CHECK(!exporting::openArchive(path, archive, error));
  CHECK_CONTAINS(error, "cannot be exported");

  // The app must not be a link, nor be outside of Products/.
  path = harness::writeArchive();
  const std::string app = path + "/Products/Applications/A.app";
  REQUIRE(rename(app.c_str(), (ut::tmpDir() + "/A.app").c_str()) == 0);
  REQUIRE(symlink((ut::tmpDir() + "/A.app").c_str(), app.c_str()) == 0);
  CHECK(!exporting::openArchive(path, archive, error));
  CHECK_CONTAINS(error, "it has no app");

  std::string info;
  REQUIRE(ut::readFile(path + "/Info.plist", info));
  info.replace(info.find("Applications/A.app"), 18, "../../A.app");
  REQUIRE(ut::writeFile(path + "/Info.plist", info));
  CHECK(!exporting::openArchive(path, archive, error));
  CHECK_CONTAINS(error, "it has no app");
}

TEST("links, FIFOs and contradicting metadata") {
  exporting::Archive archive;
  std::string error;

  // Products as a link to a directory outside of the archive.
  std::string path = harness::writeArchive();
  const std::string elsewhere = ut::tmpDir() + "/elsewhere";
  REQUIRE(rename((path + "/Products").c_str(), elsewhere.c_str()) == 0);
  REQUIRE(symlink(elsewhere.c_str(), (path + "/Products").c_str()) == 0);
  CHECK(!exporting::openArchive(path, archive, error));
  CHECK_CONTAINS(error, "Products is not a directory");
  ut::removeAll(path);
  ut::removeAll(elsewhere);

  path = harness::writeArchive();
  const std::string app = path + "/Products/Applications/A.app";
  REQUIRE(unlink((app + "/Info.plist").c_str()) == 0);
  REQUIRE(mkfifo((app + "/Info.plist").c_str(), 0600) == 0);
  CHECK(!exporting::openArchive(path, archive, error));
  ut::removeAll(path);

  path = harness::writeArchive();
  REQUIRE(rename((app + "/A").c_str(), elsewhere.c_str()) == 0);
  REQUIRE(symlink(elsewhere.c_str(), (app + "/A").c_str()) == 0);
  CHECK(!exporting::openArchive(path, archive, error));
  CHECK_CONTAINS(error, "not a Mach-O file");
  ut::removeAll(path);

  for (const char *field :
       {"<key>CFBundleIdentifier</key><string>org.example.b</string>",
        "<key>Architectures</key><array><string>x86_64</string></array>"}) {
    ut::Context context(field);
    path = harness::writeArchive();
    std::string info;
    REQUIRE(ut::readFile(path + "/Info.plist", info));
    const std::string mark = "<key>ApplicationProperties</key><dict>";
    info.insert(info.find(mark) + mark.size(), field);
    REQUIRE(ut::writeFile(path + "/Info.plist", info));
    CHECK(!exporting::openArchive(path, archive, error));
    CHECK_CONTAINS(error, "does not describe the app");
    ut::removeAll(path);
  }
}

TEST("a name with a NUL byte is refused") {
  const std::string path = harness::writeArchive();
  std::string text;
  REQUIRE(ut::readFile(path + "/Info.plist", text));
  plist::Value info;
  REQUIRE(plist::parse(text, info));
  plist::Value properties = info["ApplicationProperties"];
  properties.set("ApplicationPath",
                 plist::makeString(std::string("Applications/A\0.app", 19)));
  info.set("ApplicationProperties", properties);
  REQUIRE(ut::writeFile(path + "/Info.plist", plist::writeBinary(info)));
  // The system would take the name up to the NUL, which is there.
  const std::string apps = path + "/Products/Applications/";
  REQUIRE(rename((apps + "A.app").c_str(), (apps + "A").c_str()) == 0);
  exporting::Archive archive;
  std::string error;
  CHECK(!exporting::openArchive(path, archive, error));
  CHECK_CONTAINS(error, "it has no app");
}
