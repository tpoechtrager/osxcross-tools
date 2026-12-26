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

// String catalogs in a build (plan/resources.h). The files are
// those of Xcode 27.3 for such a project.

#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult build(const std::string &dir,
                    const std::vector<std::string> &args) {
  return harness::runProgram(
      args, dir, {"PATH=" + harness::makeFakeToolchain() + ":/usr/bin:/bin"});
}

void replaceInFile(const std::string &file, const std::string &from,
                   const std::string &to) {
  std::string text;
  REQUIRE(ut::readFile(file, text));
  REQUIRE(text.find(from) != std::string::npos);
  text.replace(text.find(from), from.size(), to);
  REQUIRE(ut::writeFile(file, text));
}

// The app project with a string catalog.
std::string copyAppWithResources(const std::string &strings) {
  const std::string dir = harness::copyProject("app");
  const std::string file = dir + "/app.xcodeproj/project.pbxproj";
  replaceInFile(file, "/* End PBXFileReference section */",
                "A1 = {isa = PBXFileReference; path = Text.xcstrings; "
                "lastKnownFileType = text.json.xcstrings; "
                "sourceTree = \"<group>\"; };\n"
                "/* End PBXFileReference section */");
  replaceInFile(file, "/* End PBXBuildFile section */",
                "B1 = {isa = PBXBuildFile; fileRef = A1; };\n"
                "/* End PBXBuildFile section */");
  replaceInFile(file, "DD573F0E95DACD73A084A0A0,\n\t\t\t);",
                "DD573F0E95DACD73A084A0A0,\nB1,\n\t\t\t);");
  replaceInFile(file, "97EB796A8315F8A57591A189,\n\t\t\t\tAE55",
                "97EB796A8315F8A57591A189,\nA1,\n\t\t\t\tAE55");
  REQUIRE(ut::writeFile(dir + "/Text.xcstrings", strings));
  return dir;
}

const char *const Strings =
    "{\"sourceLanguage\": \"en\", \"version\": \"1.0\", \"strings\": {"
    "\"%lld files\": {\"localizations\": {\"de\": {\"variations\": "
    "{\"plural\": {\"other\": {\"stringUnit\": "
    "{\"value\": \"%lld Dateien\"}}}}}}},"
    "\"hello\": {\"extractionState\": \"manual\", \"localizations\": "
    "{\"de\": {\"stringUnit\": {\"value\": \"Hallo\"}}}}}}";

plist::Value readPlist(const std::string &path) {
  std::string text;
  REQUIRE(ut::readFile(path, text));
  plist::Value value;
  REQUIRE(plist::parse(text, value));
  return value;
}

} // unnamed namespace

TEST("a string catalog") {
  const std::string dir = copyAppWithResources(Strings);
  const std::vector<std::string> args = {
      "-alltargets", "STRINGS_FILE_OUTPUT_ENCODING=UTF-8"};
  ut::RunResult result = build(dir, args);
  CHECK_EQ(result.exitCode, 0);
  const std::string resources =
      dir + "/build/Release/app.app/Contents/Resources";
  CHECK_EQ(readPlist(resources + "/de.lproj/Text.strings")["hello"].string,
           "Hallo");
  CHECK_EQ(readPlist(resources + "/en.lproj/Text.strings")["hello"].string,
           "hello");
  CHECK(readPlist(resources + "/de.lproj/Text.stringsdict")["%lld files"]
            .isDict());
  CHECK(!util::pathExists(resources + "/en.lproj/Text.stringsdict"));
  CHECK(!util::pathExists(resources + "/Text.xcstrings"));

  result = build(dir, args);
  CHECK_EQ(result.exitCode, 0);
  CHECK_NOT_CONTAINS(result.out, "CompileXCStrings ");
}

TEST("a string catalog that is not valid stops the build") {
  const std::string dir = copyAppWithResources("{\"strings\": {}}");
  const ut::RunResult result = build(dir, {"-alltargets"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out,
                 "Text.xcstrings: Missing required key 'sourceLanguage'");
  CHECK_NOT_CONTAINS(result.out, "CompileC");
}
