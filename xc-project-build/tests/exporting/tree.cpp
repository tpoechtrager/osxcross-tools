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

#include "exporting/tree.h"
#include "common/tests/harness/macho-fixtures.h"

#include <algorithm>
#include <sys/stat.h>
#include <unistd.h>

#include "common/base/util/file.h"
#include "harness/archive.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string makeApp() {
  const std::string app = ut::tmpDir() + "/A.app";
  harness::writeBundle(app, "org.example.a", "arm64-ios");
  harness::writeBundle(app + "/PlugIns/S.appex", "org.example.a.s",
                       "arm64-ios");
  harness::writeBundle(app + "/PlugIns/S.appex/Frameworks/G.framework",
                       "org.example.g", "arm64-dylib");
  harness::writeBundle(app + "/Frameworks/F.framework", "org.example.f",
                       "arm64-dylib");
  std::string dylib;
  REQUIRE(ut::readFile(app + "/Frameworks/F.framework/F", dylib));
  REQUIRE(ut::writeFile(app + "/Frameworks/libx.dylib", dylib, 0755));
  REQUIRE(ut::writeFile(app + "/Resources.bundle/data", "data"));
  return app;
}

} // unnamed namespace

TEST("the code of an app, inside out") {
  const std::string app = makeApp();
  std::vector<exporting::Unit> units;
  std::string error;
  REQUIRE(exporting::findUnits(app, units, error));
  std::vector<std::string> relative;

  for (const exporting::Unit &unit : units)
    relative.push_back(unit.relative +
                       (unit.provisionable ? " *" : ""));

  CHECK(relative ==
        std::vector<std::string>(
            {"Frameworks/F.framework", "Frameworks/libx.dylib",
             "PlugIns/S.appex/Frameworks/G.framework", "PlugIns/S.appex *",
             " *"}));
}

TEST("code that cannot be exported") {
  std::vector<exporting::Unit> units;
  std::string error;

  std::string app = makeApp();
  harness::writeBundle(app + "/SystemExtensions/x.systemextension",
                       "org.example.c", "arm64-ios");
  CHECK(!exporting::findUnits(app, units, error));
  CHECK_CONTAINS(error, "system extensions cannot be exported");
  ut::removeAll(app);

  app = makeApp();
  harness::writeBundle(app + "/AppClips/C.app", "org.example.c", "arm64-ios");
  CHECK(exporting::findUnits(app, units, error));
  CHECK_EQ(std::count_if(units.begin(), units.end(),
                         [](const exporting::Unit &unit) {
                           return unit.appClip;
                         }),
           1);
  harness::writeBundle(app + "/AppClips/D.app", "org.example.d", "arm64-ios");
  CHECK(!exporting::findUnits(app, units, error));
  CHECK_CONTAINS(error, "it must have one App Clip and nothing else");
}

TEST("the copy of an app has no link that leads out of it") {
  const std::string app = makeApp();
  REQUIRE(ut::writeFile(ut::tmpDir() + "/outside", "x"));
  REQUIRE(symlink("A", (app + "/inside").c_str()) == 0);
  std::string error;
  REQUIRE(exporting::copyApp(app, ut::tmpDir() + "/copy.app", error));
  CHECK(util::isSymlink(ut::tmpDir() + "/copy.app/inside"));

  struct stat original, copy;
  REQUIRE(stat((app + "/A").c_str(), &original) == 0);
  REQUIRE(stat((ut::tmpDir() + "/copy.app/A").c_str(), &copy) == 0);
  CHECK(original.st_ino != copy.st_ino);

  const std::string targets[] = {"../outside", ut::tmpDir() + "/outside",
                                 app + "/A", "PlugIns/../../outside"};

  for (const std::string &target : targets) {
    ut::Context context(target);
    REQUIRE(util::makeSymlink(target, app + "/link"));
    CHECK(!exporting::copyApp(app, ut::tmpDir() + "/other.app", error));
    CHECK_CONTAINS(error, "leads out of the app");
  }

  REQUIRE(unlink((app + "/link").c_str()) == 0);
  REQUIRE(mkfifo((app + "/pipe").c_str(), 0600) == 0);
  CHECK(!exporting::copyApp(app, ut::tmpDir() + "/other.app", error));
}

TEST("a chain of links to a missing place outside of the app") {
  const std::string app = makeApp();
  REQUIRE(ut::makeDirs(app + "/x"));
  REQUIRE(ut::makeDirs(app + "/d"));
  REQUIRE(symlink("../x", (app + "/d/u").c_str()) == 0);
  REQUIRE(symlink("u/../../outside", (app + "/d/link").c_str()) == 0);
  std::string error;
  CHECK(!exporting::copyApp(app, ut::tmpDir() + "/copy.app", error));
  CHECK_CONTAINS(error, "leads out of the app");
}

TEST("only the start of a resource is read") {
  const std::string app = makeApp();
  const std::string large = app + "/large";
  REQUIRE(ut::writeFile(large, "data"));
  REQUIRE(truncate(large.c_str(), static_cast<off_t>(1) << 40) == 0);
  std::vector<exporting::Unit> units;
  std::string error;
  CHECK(exporting::findUnits(app, units, error));
}

TEST("a framework cannot name an executable outside of the app") {
  const std::string app = makeApp();
  const std::string framework = app + "/Frameworks/F.framework";
  const util::Bytes code = harness::readMachO("arm64-dylib");
  REQUIRE(ut::writeFile(ut::tmpDir() + "/outside",
                        std::string(code.begin(), code.end()), 0755));
  REQUIRE(ut::makeDirs(framework));
  REQUIRE(ut::writeFile(framework + "/Info.plist",
                        "<plist version=\"1.0\"><dict>"
                        "<key>CFBundleExecutable</key>"
                        "<string>../../../outside</string></dict></plist>"));
  std::vector<exporting::Unit> units;
  std::string error;
  CHECK(!exporting::findUnits(app, units, error));
  CHECK_CONTAINS(error, "is not a file name");
}

TEST("a resource that cannot be read is an error") {
  if (geteuid() == 0)
    SKIP("root reads every file");

  const std::string app = makeApp();
  REQUIRE(ut::writeFile(app + "/secret", "data", 0));
  std::vector<exporting::Unit> units;
  std::string error;
  CHECK(!exporting::findUnits(app, units, error));
  CHECK_CONTAINS(error, "unable to read it");
}
