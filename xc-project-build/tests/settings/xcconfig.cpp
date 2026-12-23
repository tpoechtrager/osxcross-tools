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


// .xcconfig files (src/settings/xcconfig.h).

#include <string>
#include <vector>

#include "settings/xcconfig.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string join(const std::vector<std::string> &strings) {
  std::string text;

  for (const std::string &s : strings)
    text += (text.empty() ? "" : "|") + s;

  return text;
}

// The assignments as "NAME[cond=pattern]=value" lines joined with '|'.
std::string dump(const settings::XCConfig &config) {
  std::vector<std::string> lines;

  for (const settings::Assignment &assignment : config.assignments) {
    std::string line = assignment.name;

    for (const settings::Condition &condition : assignment.conditions)
      line += "[" + condition.parameter + "=" + condition.pattern + "]";

    lines.push_back(line + "=" + assignment.value);
  }

  return join(lines);
}

std::string parsed(const std::string &text) {
  settings::XCConfig config;
  std::string error;

  if (!settings::parseXCConfig(text, ut::tmpDir() + "/x.xcconfig", config,
                               error))
    return "error: " + error;

  return dump(config);
}

} // unnamed namespace

TEST("assignments, comments and blank lines") {
  CHECK_EQ(parsed("// base settings\n"
                  "BASE_VALUE = base\n"
                  "\n"
                  "OTHER_CFLAGS=-DFROM_BASE=1\n"
                  "  HEADER_SEARCH_PATHS   =   $(SRCROOT)/inc  \r\n"
                  "CUSTOM_LIST = a b // a comment\n"
                  "EMPTY =\n"),
           "BASE_VALUE=base|OTHER_CFLAGS=-DFROM_BASE=1|"
           "HEADER_SEARCH_PATHS=$(SRCROOT)/inc|CUSTOM_LIST=a b|EMPTY=");
}

TEST("conditional assignments") {
  CHECK_EQ(parsed("MY_DEFINE[sdk=macosx*] = macos\n"
                  "MY_ARCH[sdk=macosx*][arch=arm64] = mac-arm\n"
                  "MY_CFG [config=Release] = release\n"
                  "X[arch=x86_64,sdk=macosx*]=a=b\n"),
           "MY_DEFINE[sdk=macosx*]=macos|"
           "MY_ARCH[sdk=macosx*][arch=arm64]=mac-arm|"
           "MY_CFG[config=Release]=release|"
           "X[arch=x86_64,sdk=macosx*]=a=b");
}

// Xcode cuts a line at the first "//", also inside a value; projects write
// URLs as "https:/$()/example.com" for that reason.
TEST("// starts a comment anywhere") {
  CHECK_EQ(parsed("URL = https://example.com\n"), "URL=https:");
  CHECK_EQ(parsed("URL = https:/$()/example.com\n"),
           "URL=https:/$()/example.com");
}

// Measured with -showBuildSettings. The lines that a backslash joins are
// trimmed, and a comment is gone before the backslash is looked for.
TEST("a backslash at the end of a value continues it") {
  CHECK_EQ(parsed("A = x\\\ny\\\nB = z\nC = 1\n"), "A=x y B = z|C=1");
  CHECK_EQ(parsed("A = 8 \\\n   9   \\  \r\n\nB = 1\n"), "A=8 9|B=1");
  CHECK_EQ(parsed("A = \\\n\\\nb;\n"), "A=b");
  CHECK_EQ(parsed("A = 4 // c \\\nB = 5 \\// c\n6\n"), "A=4|B=5 6");
  CHECK_EQ(parsed("A = a; \\\nb\nB = 2\\\\\n3\n"), "A=a; b|B=2\\ 3");
  CHECK_EQ(parsed("A = a\\"), "A=a");
}

// Measured: E1 = value; prints value.
TEST("a semicolon at the end of a value is dropped") {
  CHECK_EQ(parsed("A = value;\nB = a;b ;\n"), "A=value|B=a;b");
}

TEST("lines that are not assignments are reported") {
  settings::XCConfig config;
  std::string error;
  REQUIRE(settings::parseXCConfig("A = 1\nnot an assignment\n1A = 2\n"
                                  "B[arch] = 3\nC = 4\n",
                                  "/c/x.xcconfig", config, error));
  CHECK_EQ(dump(config), "A=1|C=4");
  CHECK_EQ(join(config.warnings),
           "/c/x.xcconfig:2: ignored line 'not an assignment'|"
           "/c/x.xcconfig:3: ignored line '1A = 2'|"
           "/c/x.xcconfig:4: ignored line 'B[arch] = 3'");
  CHECK_EQ(config.assignments[1].origin, "/c/x.xcconfig:5");
}

TEST("includes are read in place and relative to the including file") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/sub/base.xcconfig",
                        "BASE = 1\n#include \"../common.xcconfig\"\n"));
  REQUIRE(ut::writeFile(dir + "/common.xcconfig", "COMMON = 2\n"));
  REQUIRE(ut::writeFile(dir + "/project.xcconfig",
                        "FIRST = 0\n"
                        "#include \"sub/base.xcconfig\"\n"
                        "#include? \"missing.xcconfig\"\n"
                        "#include \"" + dir + "/common.xcconfig\"\n"
                        "LAST = 3\n"));

  settings::XCConfig config;
  std::string error;
  REQUIRE(settings::readXCConfig(dir + "/project.xcconfig", "", config, error));
  CHECK_EQ(dump(config), "FIRST=0|BASE=1|COMMON=2|COMMON=2|LAST=3");
  CHECK_EQ(join(config.files),
           dir + "/project.xcconfig|" + dir + "/sub/base.xcconfig|" + dir +
               "/sub/../common.xcconfig|" + dir + "/common.xcconfig");
  CHECK_EQ(config.assignments[1].origin, dir + "/sub/base.xcconfig:1");
  CHECK(config.warnings.empty());
}

// Measured with -showBuildSettings.
TEST("includes are looked for up the include chain and in the project") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/c/top.xcconfig",
                        "# include \"l/a\"\n#include \"p.txt\"\n"));
  REQUIRE(ut::writeFile(dir + "/c/l/a.xcconfig", "#include \"m/b\"\n"));
  REQUIRE(ut::writeFile(dir + "/c/l/m/b.xcconfig",
                        "#include \"d\"\n#include \"e\"\n#include \"f\"\n"));
  REQUIRE(ut::writeFile(dir + "/c/l/m/d.xcconfig", "D = m\n"));
  REQUIRE(ut::writeFile(dir + "/c/l/d.xcconfig", "D = l\n"));
  REQUIRE(ut::writeFile(dir + "/c/l/e.xcconfig", "E = l\n"));
  REQUIRE(ut::writeFile(dir + "/c/e.xcconfig", "E = c\n"));
  REQUIRE(ut::writeFile(dir + "/c/f", "F = bare\n"));
  REQUIRE(ut::writeFile(dir + "/c/f.xcconfig", "F = extension\n"));
  REQUIRE(ut::writeFile(dir + "/p.txt", "P = project\n"));

  settings::XCConfig config;
  std::string error;
  CHECK(settings::readXCConfig(dir + "/c/top.xcconfig", dir, config, error));
  CHECK_EQ(error, "");
  CHECK_EQ(dump(config), "D=m|E=l|F=bare|P=project");
}

TEST("CR and U+2028 end a line") {
  CHECK_EQ(parsed("A = 1\rB = 2 // c\r\nC = 3\xe2\x80\xa8" "D = 4\x0b" "5"),
           "A=1|B=2|C=3|D=4\x0b" "5");
}

TEST("a missing include is an error") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/a.xcconfig", "\n#include \"b.xcconfig\"\n"));

  settings::XCConfig config;
  std::string error;
  CHECK(!settings::readXCConfig(dir + "/a.xcconfig", "", config, error));
  CHECK_EQ(error, dir + "/a.xcconfig:2: cannot find the included file "
                      "b.xcconfig");
  CHECK(!settings::readXCConfig(dir + "/none.xcconfig", "", config, error));
  CHECK_EQ(error, "cannot read " + dir + "/none.xcconfig");
}

TEST("includes of the developer directory are skipped") {
  settings::XCConfig config;
  std::string error;
  REQUIRE(settings::parseXCConfig(
      "#include \"<DEVELOPER_DIR>/Makefiles/x.xcconfig\"\n", "/c/x.xcconfig",
      config, error));
  CHECK_EQ(join(config.warnings),
           "/c/x.xcconfig:1: skipped <DEVELOPER_DIR>/Makefiles/x.xcconfig "
           "(no developer directory)");
}

TEST("malformed and looping includes") {
  for (const char *line : {"#include base.xcconfig", "#include\"a\"",
                           "#include ? \"a\"", "#include \"a\";"})
    CHECK_EQ(parsed(line),
             "error: " + ut::tmpDir() +
                 "/x.xcconfig:1: expected a quoted file name after #include");

  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/loop.xcconfig",
                        "A = 1\n#include \"loop.xcconfig\"\nB = 2\n"));
  settings::XCConfig config;
  std::string error;
  CHECK(settings::readXCConfig(dir + "/loop.xcconfig", "", config, error));
  CHECK_EQ(dump(config), "A=1|B=2");
  CHECK_CONTAINS(join(config.warnings), "which includes this file");
}
