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


// Projects and workspaces with their schemes (src/project/container.h).

#include <string>

#include "framework/files.h"
#include "framework/test.h"
#include "harness/program.h"
#include "project/container.h"

TEST("a project without scheme files gets a scheme for each target") {
  project::Container container;
  std::string error;
  const std::string path = harness::projectDir("model") + "/Model.xcodeproj";
  REQUIRE(project::openContainer(path, "tester", container, error));
  CHECK(!container.isWorkspace);
  REQUIRE(container.projects.size() == 1u);
  REQUIRE(container.schemes.size() == 3u);

  const project::Scheme *scheme = container.findScheme("util");
  REQUIRE(scheme);
  CHECK_EQ(scheme->containerPath, path);
  CHECK_EQ(scheme->launchConfiguration, "Debug");
  CHECK_EQ(scheme->archiveConfiguration, "Release");
  REQUIRE(scheme->getBuildables(project::RUN).size() == 1u);
  CHECK_EQ(scheme->getBuildables(project::RUN)[0]->blueprintIdentifier,
           "A0000000000000000000T002");
  CHECK_EQ(scheme->getBuildables(project::RUN)[0]->referencedContainer,
           "container:Model.xcodeproj");
  CHECK(!container.findScheme("Util"));
}

TEST("a workspace with its schemes and those of its projects") {
  const std::string dir = ut::tmpDir();
  harness::copyProject("tool");
  harness::copyProject("model");
  REQUIRE(ut::writeFile(dir + "/W.xcworkspace/contents.xcworkspacedata",
                        "<Workspace version='1.0'>"
                        "<FileRef location='group:tool/tool.xcodeproj'/>"
                        "<FileRef location='group:missing/M.xcodeproj'/>"
                        "<FileRef location='group:model/Model.xcodeproj'/>"
                        "</Workspace>"));
  REQUIRE(ut::writeFile(dir + "/W.xcworkspace/xcshareddata/xcschemes/"
                              "All.xcscheme",
                        "<Scheme/>"));
  REQUIRE(ut::writeFile(dir + "/model/Model.xcodeproj/xcshareddata/"
                              "xcschemes/Shared.xcscheme",
                        "<Scheme/>"));

  project::Container container;
  std::string error;
  REQUIRE(project::openContainer(dir + "/W.xcworkspace", "tester", container,
                                 error));
  CHECK(container.isWorkspace);
  REQUIRE(container.projects.size() == 2u);
  CHECK_EQ(container.projects[1].name, "Model");
  REQUIRE(container.schemes.size() == 3u);
  CHECK_EQ(container.schemes[0].name, "All");
  CHECK_EQ(container.schemes[0].containerPath, dir + "/W.xcworkspace");
  CHECK_EQ(container.schemes[1].name, "tool");
  CHECK_EQ(container.schemes[2].name, "Shared");
  REQUIRE(container.warnings.size() == 1u);
  CHECK_EQ(container.warnings[0],
           "cannot read " + dir + "/missing/M.xcodeproj/project.pbxproj");
}

TEST("the project or workspace in a directory") {
  const std::string dir = ut::tmpDir();
  std::string path;
  std::string error;
  CHECK(!project::findContainer(dir, path, error));
  CHECK_EQ(error, "The directory " + dir +
                      " does not contain an Xcode project, workspace or "
                      "package.");

  REQUIRE(ut::writeFile(dir + "/W.xcworkspace/contents.xcworkspacedata",
                        ""));
  REQUIRE(project::findContainer(dir, path, error));
  CHECK_EQ(path, dir + "/W.xcworkspace");

  REQUIRE(ut::writeFile(dir + "/P.xcodeproj/project.pbxproj", ""));
  REQUIRE(project::findContainer(dir, path, error));
  CHECK_EQ(path, dir + "/P.xcodeproj");

  REQUIRE(ut::writeFile(dir + "/Q.xcodeproj/project.pbxproj", ""));
  CHECK(!project::findContainer(dir, path, error));
  CHECK_EQ(error, "The directory " + dir +
                      " contains 2 projects. Specify which one to use with "
                      "-project.");
  CHECK(!project::findContainer(dir + "/none", path, error));
  CHECK_EQ(error, "cannot read the directory " + dir + "/none");
}
