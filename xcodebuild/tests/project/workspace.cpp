/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


// Workspaces (src/project/workspace.h).

#include <string>
#include <vector>

#include "project/workspace.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string join(const std::vector<std::string> &strings) {
  std::string text;

  for (const std::string &s : strings)
    text += (text.empty() ? "" : ",") + s;

  return text;
}

} // unnamed namespace

TEST("trailing slashes are removed from a container path") {
  CHECK_EQ(project::stripSlashes("a/b.xcodeproj"), "a/b.xcodeproj");
  CHECK_EQ(project::stripSlashes("a/b.xcodeproj/"), "a/b.xcodeproj");
  CHECK_EQ(project::stripSlashes("a/b.xcodeproj///"), "a/b.xcodeproj");
  CHECK_EQ(project::stripSlashes("/"), "/");
  CHECK_EQ(project::stripSlashes("//"), "/");
  CHECK_EQ(project::stripSlashes(""), "");
}

TEST("locations") {
  CHECK_EQ(project::resolveLocation("group:App/App.xcodeproj", "/w/g", "/w"),
           "/w/g/App/App.xcodeproj");
  CHECK_EQ(project::resolveLocation("container:App.xcodeproj", "/w/g", "/w"),
           "/w/App.xcodeproj");
  CHECK_EQ(project::resolveLocation("absolute:/a/A.xcodeproj", "/w/g", "/w"),
           "/a/A.xcodeproj");
  CHECK_EQ(project::resolveLocation("group:/a/A.xcodeproj", "/w/g", "/w"),
           "/a/A.xcodeproj");
  CHECK_EQ(project::resolveLocation("self:", "/w/g", "/w", "/w/P.xcodeproj"),
           "/w/P.xcodeproj");
  CHECK_EQ(project::resolveLocation("container:", "/w/g", "/w"), "/w");
  CHECK_EQ(project::resolveLocation("developer:Tools/x", "/w/g", "/w"), "");
  CHECK_EQ(project::resolveLocation("App.xcodeproj", "/w/g", "/w"), "");
}

TEST("a workspace with two projects") {
  const std::string dir = ut::tmpDir() + "/ws";
  REQUIRE(ut::writeFile(
      dir + "/Both.xcworkspace/contents.xcworkspacedata",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<Workspace\n"
      "   version = \"1.0\">\n"
      "   <FileRef\n"
      "      location = \"group:App/App.xcodeproj\">\n"
      "   </FileRef>\n"
      "   <FileRef\n"
      "      location = \"group:Lib/Lib.xcodeproj\">\n"
      "   </FileRef>\n"
      "</Workspace>\n"));

  project::Workspace workspace;
  std::string error;
  REQUIRE(project::readWorkspace(dir + "/Both.xcworkspace/", workspace,
                                 error));
  CHECK_EQ(workspace.name, "Both");
  CHECK_EQ(workspace.path, dir + "/Both.xcworkspace");
  CHECK_EQ(workspace.containerDir, dir);
  CHECK_EQ(join(workspace.getProjectPaths()),
           dir + "/App/App.xcodeproj," + dir + "/Lib/Lib.xcodeproj");
  CHECK(workspace.warnings.empty());
}

TEST("groups and other files in a workspace") {
  project::Workspace workspace;
  std::string error;
  REQUIRE(project::parseWorkspace(
      "<Workspace version='1.0'>"
      "<FileRef location='group:README.md'/>"
      "<Group location='container:libs' name='Libraries'>"
      "<FileRef location='group:z/Z.xcodeproj'/>"
      "<Group location='group:more' name='More'>"
      "<FileRef location='group:Y.xcodeproj'/>"
      "</Group>"
      "<FileRef location='developer:Library/X.xcodeproj'/>"
      "</Group>"
      "<FileRef location='absolute:/abs/A.xcodeproj'/>"
      "</Workspace>",
      "/w/W.xcworkspace", workspace, error));
  REQUIRE(workspace.items.size() == 3u);
  CHECK(workspace.items[1].isGroup);
  CHECK_EQ(workspace.items[1].name, "Libraries");
  CHECK_EQ(workspace.items[1].path, "/w/libs");
  CHECK_EQ(join(workspace.getProjectPaths()),
           "/w/libs/z/Z.xcodeproj,/w/libs/more/Y.xcodeproj,"
           "/abs/A.xcodeproj");
  CHECK_EQ(join(workspace.warnings),
           "cannot resolve the location 'developer:Library/X.xcodeproj'");
}

TEST("the workspace inside a project") {
  project::Workspace workspace;
  std::string error;
  REQUIRE(project::parseWorkspace(
      "<Workspace version='1.0'><FileRef location='self:'/></Workspace>",
      "/p/P.xcodeproj/project.xcworkspace", workspace, error));
  CHECK_EQ(workspace.name, "project");
  CHECK_EQ(workspace.containerDir, "/p");
  CHECK_EQ(join(workspace.getProjectPaths()), "/p/P.xcodeproj");
}

TEST("errors in workspaces") {
  project::Workspace workspace;
  std::string error;
  CHECK(!project::parseWorkspace("<Scheme/>", "/w/W.xcworkspace", workspace,
                                 error));
  CHECK_EQ(error, "the root element is not <Workspace>");
  CHECK(!project::parseWorkspace("<Workspace>", "/w/W.xcworkspace",
                                 workspace, error));
  CHECK_EQ(error, "line 1: unterminated element Workspace");
  CHECK(!project::readWorkspace(ut::tmpDir() + "/No.xcworkspace", workspace,
                                error));
  CHECK_EQ(error, "cannot read " + ut::tmpDir() +
                      "/No.xcworkspace/contents.xcworkspacedata");
}
