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


// Script phases, script rules, external build tools and scheme actions with
// options of the sed and ln of macOS (src/exec/script-tools.h).

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult build(const std::string &dir,
                    const std::vector<std::string> &args) {
  const std::string bin = harness::makeFakeToolchain();
  std::vector<std::string> all = args;
  all.push_back("CODE_SIGNING_ALLOWED=NO");
  return harness::runProgram(all, dir, {"PATH=" + bin + ":/usr/bin:/bin"});
}

// Replaces the first match in a file of a project.
void edit(const std::string &path, const std::string &from,
          const std::string &to) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  const size_t at = content.find(from);
  REQUIRE(at != std::string::npos);
  content.replace(at, from.size(), to);
  REQUIRE(ut::writeFile(path, content));
}

// What a script does for a framework: a header rewritten in place and a
// link to a directory that is replaced.
const char Commands[] = "echo a > t && sed -i '' -e s/a/b/ t && "
                        "mkdir -p one two && ln -sfn one l && "
                        "ln -sfh two l && ";

} // unnamed namespace

TEST("a script phase uses the options of macOS") {
  const std::string dir = harness::copyProject("names");
  edit(dir + "/names.xcodeproj/project.pbxproj", "shellScript = \"echo",
       std::string("shellScript = \"cd \\\"$TEMP_DIR\\\" && ") + Commands +
           "cp t \\\"$SRCROOT/t\\\" && readlink l > \\\"$SRCROOT/l\\\"\\n"
           "echo");
  const ut::RunResult r = build(dir, {"-alltargets"});
  CHECK_EQ(r.exitCode, 0);
  std::string content;
  CHECK(ut::readFile(dir + "/t", content));
  CHECK_EQ(content, "b\n");
  CHECK(ut::readFile(dir + "/l", content));
  CHECK_EQ(content, "two\n");
}

TEST("the script of a rule uses the options of macOS") {
  const std::string dir = harness::copyProject("rules");
  edit(dir + "/rules.xcodeproj/project.pbxproj", "script = \"env |",
       std::string("script = \"cd \\\"$DERIVED_FILE_DIR\\\" && ") + Commands +
           "cp t \\\"$SRCROOT/t\\\"\\ncd \\\"$SRCROOT\\\"\\nenv |");
  CHECK_EQ(build(dir, {"-target", "App"}).exitCode, 0);
  std::string content;
  CHECK(ut::readFile(dir + "/t", content));
  CHECK_EQ(content, "b\n");
}

TEST("an external build tool uses the options of macOS") {
  const std::string dir = harness::copyProject("legacy");
  edit(dir + "/scripts/tool.sh", "[ \"$1\" != fail ]",
       std::string(Commands) + "cp t ../t && [ \"$1\" != fail ]");
  CHECK_EQ(build(dir, {"-target", "Make"}).exitCode, 0);
  std::string content;
  CHECK(ut::readFile(dir + "/t", content));
  CHECK_EQ(content, "b\n");
}

TEST("a scheme action uses the options of macOS") {
  const std::string dir = harness::copyProject("legacy");
  edit(dir + "/legacy.xcodeproj/xcshareddata/xcschemes/Actions.xcscheme",
       "echo ran pre",
       "cd ${TMPDIR:-/tmp} &amp;&amp; echo a > t &amp;&amp; "
       "sed -i '' -e s/a/b/ t &amp;&amp; cat t");
  const ut::RunResult r = build(
      dir, {"-scheme", "Actions", "-derivedDataPath", ut::tmpDir() + "/dd"});
  CHECK_EQ(r.exitCode, 0);
  CHECK_CONTAINS(r.out, "\nb\n");
}

#if defined(__linux__) || defined(__OpenBSD__)
TEST("a script runs again when the programs for it change") {
  const std::string dir = harness::copyProject("rules");
  const std::string bin = harness::makeFakeToolchain();
  const auto again = [&dir, &bin](const std::string &cache) {
    return harness::runProgram(
        {"-target", "App", "CODE_SIGNING_ALLOWED=NO"}, dir,
        {"PATH=" + bin + ":/usr/bin:/bin", "XDG_CACHE_HOME=" + cache});
  };

  // A file in the way of the directory: the scripts get no programs.
  REQUIRE(ut::writeFile(ut::tmpDir() + "/file", ""));
  const ut::RunResult without = again(ut::tmpDir() + "/file");
  CHECK_EQ(without.exitCode, 0);
  CHECK_CONTAINS(without.out, "RuleScriptExecution");
  CHECK_NOT_CONTAINS(again(ut::tmpDir() + "/file").out, "RuleScriptExecution");

  const ut::RunResult with = again(ut::tmpDir() + "/cache");
  CHECK_EQ(with.exitCode, 0);
  CHECK_CONTAINS(with.out, "RuleScriptExecution");
  CHECK_NOT_CONTAINS(again(ut::tmpDir() + "/cache").out,
                     "RuleScriptExecution");
}
#endif

#ifndef __APPLE__
TEST("a script finds plutil, PlistBuddy and ditto of these tools") {
  const std::string dir = harness::copyProject("names");
  const std::string bin = ut::tmpDir() + "/tools";

  for (const char *name : {"/plutil", "/PlistBuddy", "/ditto"})
    REQUIRE(ut::writeFile(bin + name, "#!/bin/sh\necho ours\n", 0755));

  edit(dir + "/names.xcodeproj/project.pbxproj", "shellScript = \"echo",
       "shellScript = \"{ plutil; PlistBuddy; ditto; } > "
       "\\\"$SRCROOT/used\\\"\\necho");
  const std::string fake = harness::makeFakeToolchain();
  const ut::RunResult r = harness::runProgram(
      {"-alltargets", "CODE_SIGNING_ALLOWED=NO"}, dir,
      {"PATH=" + fake + ":" + bin + ":/usr/bin:/bin"});
  CHECK_EQ(r.exitCode, 0);
  std::string content;
  CHECK(ut::readFile(dir + "/used", content));
  CHECK_EQ(content, "ours\nours\nours\n");
}
#endif

#ifndef __APPLE__
// Only on hosts without the programs at their paths of macOS.
TEST("scripts may call the tools by their paths of macOS") {
  if (ut::pathExists("/usr/bin/plutil") ||
      ut::pathExists("/usr/libexec/PlistBuddy") ||
      ut::pathExists("/usr/bin/ditto"))
    SKIP("the host has the programs");

  const std::string dir = harness::copyProject("rules");
  const std::string bin = harness::makeFakeToolchain();
  const std::string tools = ut::tmpDir() + "/tools";

  for (const char *name : {"/plutil", "/PlistBuddy", "/ditto"})
    REQUIRE(ut::writeFile(tools + name, "#!/bin/sh\necho ours\n", 0755));

  edit(dir + "/rules.xcodeproj/project.pbxproj", "script = \"env |",
       "script = \"BUDDY=/usr/libexec/PlistBuddy; { [ -x /usr/bin/plutil ] "
       "&& /usr/bin/plutil && $BUDDY && /usr/bin/ditto; } > "
       "\\\"$SRCROOT/used\\\"\\nenv |");
  const auto run = [&] {
    return harness::runProgram(
        {"-target", "App", "CODE_SIGNING_ALLOWED=NO"}, dir,
        {"PATH=" + bin + ":" + tools + ":/usr/bin:/bin"});
  };

  ut::RunResult r = run();
  CHECK_EQ(r.exitCode, 0);
  CHECK_CONTAINS(r.out, "note: /usr/bin/plutil and /usr/libexec/PlistBuddy "
                        "and /usr/bin/ditto replaced in the script");
  std::string content;
  CHECK(ut::readFile(dir + "/used", content));
  CHECK_EQ(content, "ours\nours\nours\n");

  CHECK_NOT_CONTAINS(run().out, "RuleScriptExecution");

  // The tool is replaced at its path.
  REQUIRE(ut::writeFile(tools + "/plutil", "#!/bin/sh\necho newer\n", 0755));
  r = run();
  CHECK_CONTAINS(r.out, "RuleScriptExecution");
  CHECK(ut::readFile(dir + "/used", content));
  CHECK_EQ(content, "newer\nours\nours\n");
}

TEST("a script phase and a scheme action with a path of macOS") {
  if (ut::pathExists("/usr/bin/plutil"))
    SKIP("the host has the program");

  const std::string tools = ut::tmpDir() + "/tools";
  REQUIRE(ut::writeFile(tools + "/plutil", "#!/bin/sh\necho ours\n", 0755));
  std::string dir = harness::copyProject("names");
  edit(dir + "/names.xcodeproj/project.pbxproj", "shellScript = \"echo",
       "shellScript = \"/usr/bin/plutil > \\\"$SRCROOT/used\\\"\\necho");
  const std::string bin = harness::makeFakeToolchain();
  const std::vector<std::string> env = {"PATH=" + bin + ":" + tools +
                                        ":/usr/bin:/bin"};
  CHECK_EQ(harness::runProgram({"-alltargets", "CODE_SIGNING_ALLOWED=NO"},
                               dir, env)
               .exitCode,
           0);
  std::string content;
  CHECK(ut::readFile(dir + "/used", content));
  CHECK_EQ(content, "ours\n");

  dir = harness::copyProject("legacy");
  edit(dir + "/legacy.xcodeproj/xcshareddata/xcschemes/Actions.xcscheme",
       "echo ran pre", "/usr/bin/plutil");
  const ut::RunResult r = harness::runProgram(
      {"-scheme", "Actions", "-derivedDataPath", ut::tmpDir() + "/dd",
       "CODE_SIGNING_ALLOWED=NO"},
      dir, env);
  CHECK_EQ(r.exitCode, 0);
  CHECK_CONTAINS(r.out, "\nours\n");
}
#endif
