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

// Fixed paths of tools in scripts (src/plan/tool-paths.h).

#include <string>

#include "plan/tool-paths.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// The tools in a directory 'links', with their fixed paths in "/nowhere".
plan::ScriptTools getTools(const std::string &links = "/links") {
  plan::ScriptTools tools;
  tools.directory = links;

  for (const char *name : {"plutil", "PlistBuddy"}) {
    plan::ScriptTool tool;
    tool.name = name;
    tool.fixedPath = std::string("/nowhere/") + name;
    tools.tools.push_back(tool);
  }

  return tools;
}

std::string replace(const std::string &script,
                    const std::string &shell = "/bin/sh") {
  return plan::replaceToolPaths(script, shell, getTools()).script;
}

} // unnamed namespace

TEST("whole fixed paths of tools are replaced") {
  CHECK_EQ(replace("/nowhere/plutil -lint a"), "/links/plutil -lint a");
  CHECK_EQ(replace("\"/nowhere/PlistBuddy\" -c x\n"),
           "\"/links/PlistBuddy\" -c x\n");
  CHECK_EQ(replace("B='/nowhere/PlistBuddy'"), "B='/links/PlistBuddy'");
  CHECK_EQ(replace("$(/nowhere/plutil -p a)"), "$(/links/plutil -p a)");
  CHECK_EQ(replace("`/nowhere/plutil`;/nowhere/plutil|x"),
           "`/links/plutil`;/links/plutil|x");
  CHECK_EQ(replace("[ -x /nowhere/plutil ]"), "[ -x /links/plutil ]");
  CHECK_EQ(replace("# /nowhere/plutil"), "# /links/plutil");

  for (const char *script :
       {"$DEVELOPER_DIR/nowhere/plutil", "${DEVELOPER_DIR}/nowhere/plutil",
        "$(xcode-select -p)/nowhere/plutil", "/a/nowhere/plutil",
        "./nowhere/plutil", "a-/nowhere/plutil", "/nowhere/plutil2",
        "/nowhere/plutil.sh", "/nowhere/plutil/x", "/nowhere/PlistBuddy_"}) {
    const plan::ToolPaths result =
        plan::replaceToolPaths(script, "/bin/sh", getTools());
    CHECK_EQ(result.script, script);
    CHECK_EQ(result.note, "");
  }
}

TEST("a quote before a fixed path must open a string") {
  for (const char *before :
       {"", "x ", "x\t", "x\n", "x\r\n", "X=", "$(", "(", "x;", "x&&",
        "x|", "x<", "x>"}) {
    for (const std::string quote : {"\"", "'"}) {
      const std::string script = before + quote + "/nowhere/plutil" + quote;
      CHECK_EQ(replace(script),
               before + quote + "/links/plutil" + quote);
    }
  }

  // A closing quote after a space looks like an opening one.
  CHECK_EQ(replace("\"$A \"/nowhere/plutil"), "\"$A \"/links/plutil");

  for (const char *script :
       {"\"$X\"/nowhere/plutil", "\"${X}\"/nowhere/plutil",
        "\"$(xcode-select -p)\"/nowhere/plutil", "'a'/nowhere/plutil",
        "\"`pwd`\"/nowhere/plutil", "\"$X/\"'/nowhere/plutil'",
        "$X\"/nowhere/plutil\""}) {
    const plan::ToolPaths result =
        plan::replaceToolPaths(script, "/bin/sh", getTools());
    CHECK_EQ(result.script, script);
    CHECK_EQ(result.note, "");
  }
}

TEST("fixed paths are replaced for the shells of the sh family") {
  for (const char *shell : {"/bin/sh", "/bin/bash", "/usr/local/bin/zsh",
                            "dash", "/bin/ksh"})
    CHECK_EQ(replace("/nowhere/plutil", shell), "/links/plutil");

  for (const char *shell : {"/usr/bin/python3", "/usr/bin/perl", "/bin/csh",
                            "/usr/bin/env bash"})
    CHECK_EQ(replace("/nowhere/plutil", shell), "/nowhere/plutil");
}

TEST("a fixed path that the host has stays") {
  plan::ScriptTools tools = getTools();
  tools.tools[0].fixedPath = ut::tmpDir() + "/plutil";
  REQUIRE(ut::writeFile(tools.tools[0].fixedPath, ""));
  const plan::ToolPaths result = plan::replaceToolPaths(
      tools.tools[0].fixedPath + " a", "/bin/sh", tools);
  CHECK_EQ(result.script, tools.tools[0].fixedPath + " a");
  CHECK_EQ(result.note, "");
}

TEST("the note names what was replaced, or why nothing was") {
  plan::ToolPaths result = plan::replaceToolPaths(
      "/nowhere/plutil; /nowhere/plutil; /nowhere/PlistBuddy", "/bin/sh",
      getTools());
  CHECK_EQ(result.note, "note: /nowhere/plutil and /nowhere/PlistBuddy "
                        "replaced in the script by the tools in /links");

  // Without quotes, the script cannot have the path of the link.
  result = plan::replaceToolPaths("/nowhere/plutil", "/bin/sh",
                                  getTools("/a b"));
  CHECK_EQ(result.script, "/nowhere/plutil");
  CHECK_EQ(result.note,
           "warning: /nowhere/plutil not replaced in the script: a script "
           "cannot take the path /a b without quotes");
}
