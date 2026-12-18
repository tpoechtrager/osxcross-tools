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

#include "harness/bundles.h"

#include "common/tests/harness/macho-fixtures.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

namespace {

void writeMachO(const std::string &fixture, const std::string &path) {
  REQUIRE(ut::writeFile(path, util::toString(readMachO(fixture)), 0755));
}

} // unnamed namespace

void writeInfoPlist(const std::string &path, const std::string &identifier,
                    const std::string &executable) {
  REQUIRE(ut::writeFile(
      path, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<plist version=\"1.0\">\n<dict>\n"
            "\t<key>CFBundleIdentifier</key>\n\t<string>" +
                identifier +
                "</string>\n"
                "\t<key>CFBundleExecutable</key>\n\t<string>" +
                executable + "</string>\n</dict>\n</plist>\n"));
}

std::string makeMacApp() {
  const std::string app = ut::tmpDir() + "/App.app";
  const std::string contents = app + "/Contents";
  writeInfoPlist(contents + "/Info.plist", "com.example.app", "App");
  REQUIRE(ut::writeFile(contents + "/PkgInfo", "APPL????"));
  writeMachO("arm64-exe", contents + "/MacOS/App");
  writeMachO("x86_64-exe", contents + "/MacOS/helper");
  REQUIRE(ut::writeFile(contents + "/Resources/a.txt", "resource a\n"));
  REQUIRE(ut::makeSymlink("a.txt", contents + "/Resources/link"));
  REQUIRE(ut::writeFile(contents + "/Resources/en.lproj/Localizable.strings",
                        "\"a\" = \"b\";\n"));
  REQUIRE(ut::writeFile(contents + "/Resources/.DS_Store", "junk"));

  const std::string framework = contents + "/Frameworks/Lib.framework";
  writeMachO("arm64-dylib", framework + "/Versions/A/Lib");
  writeInfoPlist(framework + "/Versions/A/Resources/Info.plist",
                 "com.example.lib", "Lib");
  REQUIRE(ut::makeSymlink("A", framework + "/Versions/Current"));
  REQUIRE(ut::makeSymlink("Versions/Current/Lib", framework + "/Lib"));
  REQUIRE(ut::makeSymlink("Versions/Current/Resources",
                          framework + "/Resources"));

  const std::string plugin = contents + "/PlugIns/Plugin.bundle/Contents";
  writeInfoPlist(plugin + "/Info.plist", "com.example.plugin", "Plugin");
  writeMachO("arm64-bundle", plugin + "/MacOS/Plugin");
  return app;
}

std::string makePowerPCApp() {
  const std::string app = ut::tmpDir() + "/Ppc.app";
  const std::string contents = app + "/Contents";
  writeInfoPlist(contents + "/Info.plist", "com.example.ppc", "Ppc");
  writeMachO("universal-ppc", contents + "/MacOS/Ppc");
  writeMachO("ppc64-exe", contents + "/MacOS/helper");
  REQUIRE(ut::writeFile(contents + "/Resources/a.txt", "resource a\n"));

  const std::string framework = contents + "/Frameworks/Lib.framework";
  writeMachO("ppc-dylib", framework + "/Versions/A/Lib");
  writeInfoPlist(framework + "/Versions/A/Resources/Info.plist",
                 "com.example.lib", "Lib");
  REQUIRE(ut::makeSymlink("A", framework + "/Versions/Current"));
  REQUIRE(ut::makeSymlink("Versions/Current/Lib", framework + "/Lib"));
  REQUIRE(ut::makeSymlink("Versions/Current/Resources",
                          framework + "/Resources"));

  const std::string plugin = contents + "/PlugIns/Plugin.bundle/Contents";
  writeInfoPlist(plugin + "/Info.plist", "com.example.plugin", "Plugin");
  writeMachO("ppc-bundle", plugin + "/MacOS/Plugin");
  return app;
}

std::string makeShallowApp() {
  const std::string app = ut::tmpDir() + "/Mobile.app";
  writeInfoPlist(app + "/Info.plist", "com.example.mobile", "Mobile");
  writeMachO("arm64-ios", app + "/Mobile");
  REQUIRE(ut::writeFile(app + "/Assets.car", "assets"));
  REQUIRE(ut::writeFile(app + "/Base.lproj/Main.strings", "main"));
  writeInfoPlist(app + "/Frameworks/Shallow.framework/Info.plist",
                 "com.example.shallow", "Shallow");
  writeMachO("arm64-ios", app + "/Frameworks/Shallow.framework/Shallow");
  return app;
}

BundleCheck checkBundle(const std::string &content,
                        const std::string &executable,
                        const std::string &infoPlist) {
  BundleCheck check;
  check.process = ut::runProcess(
      {requirePython(), "-I", ut::sourceDir() + "/tests/scripts/csbundle.py",
       content, executable, infoPlist},
      {"PATH=/usr/bin:/bin"}, std::string(), std::string(),
      6 * ut::DefaultTimeoutSeconds);

  if (check.process.exitCode != 0 && check.process.exitCode != 1)
    FAIL("csbundle.py failed:\n" + check.process.err);

  for (const std::string &line : ut::splitLines(check.process.out)) {
    if (!line.compare(0, 6, "error="))
      check.errors += line.substr(6) + "\n";
    else if (!line.compare(0, 7, "files2="))
      check.files2 = line.substr(7);
    else if (!line.compare(0, 6, "files="))
      check.files = line.substr(6);
  }

  return check;
}

} // namespace harness
