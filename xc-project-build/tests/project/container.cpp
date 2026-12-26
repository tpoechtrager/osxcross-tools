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


// Projects and workspaces with their schemes (src/project/container.h).

#include <string>

#include "harness/program.h"
#include "project/container.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("a project without scheme files gets a scheme for each target") {
  project::Container container;
  std::string error;
  const std::string path = harness::projectDir("model") + "/Model.xcodeproj";
  REQUIRE(project::openContainer(path, "tester", container, error));
  CHECK(!container.isWorkspace);
  REQUIRE(container.projects.size() == 1u);
  REQUIRE(container.schemes.size() == 3u);

  const project::Scheme *scheme = container.findScheme("util", /*build=*/false);
  REQUIRE(scheme);
  CHECK_EQ(scheme->containerPath, path);
  CHECK_EQ(scheme->launchConfiguration, "Debug");
  CHECK_EQ(scheme->archiveConfiguration, "Release");
  REQUIRE(scheme->getBuildables(project::RUN).size() == 1u);
  CHECK_EQ(scheme->getBuildables(project::RUN)[0]->blueprintIdentifier,
           "A0000000000000000000T002");
  CHECK_EQ(scheme->getBuildables(project::RUN)[0]->referencedContainer,
           "container:Model.xcodeproj");
  CHECK(!container.findScheme("Util", /*build=*/false));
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
  // Sorted by name without regard to case; the shared scheme of the
  // workspace and those of the projects are in one list, and a project with
  // a shared scheme gets the schemes of its targets as well.
  std::string names;

  for (const project::Scheme &scheme : container.schemes)
    names += (names.empty() ? "" : " ") + scheme.listName;

  // Both projects have a target "tool".
  CHECK_EQ(names, "all All Shared tool (Model project) tool (tool project) "
                  "util");
  const project::Scheme *workspaceScheme = nullptr;

  for (const project::Scheme &scheme : container.schemes) {
    if (scheme.name == "All")
      workspaceScheme = &scheme;
  }

  REQUIRE(workspaceScheme);
  CHECK_EQ(workspaceScheme->containerPath, dir + "/W.xcworkspace");
  REQUIRE(container.warnings.size() == 1u);
  CHECK_EQ(container.warnings[0],
           "cannot read " + dir + "/missing/M.xcodeproj/project.pbxproj");
}

TEST("schemes of the same name in several projects of a workspace") {
  // Measured with ws-same: P2 and P1 (in this order in the workspace) both
  // have a scheme Common.
  const std::string dir = ut::tmpDir();
  harness::copyProject("tool");
  harness::copyProject("model");
  REQUIRE(ut::writeFile(dir + "/W.xcworkspace/contents.xcworkspacedata",
                        "<Workspace version='1.0'>"
                        "<FileRef location='group:tool/tool.xcodeproj'/>"
                        "<FileRef location='group:model/Model.xcodeproj'/>"
                        "</Workspace>"));

  for (const char *project : {"tool/tool", "model/Model"})
    REQUIRE(ut::writeFile(dir + "/" + project + ".xcodeproj/xcshareddata/"
                                "xcschemes/Common.xcscheme",
                          "<Scheme/>"));

  project::Container container;
  std::string error;
  REQUIRE(project::openContainer(dir + "/W.xcworkspace", "tester", container,
                                 error));
  std::string names;

  for (const project::Scheme &scheme : container.schemes)
    names += "|" + scheme.listName;

  CHECK_EQ(names, "|all|Common (Model project)|Common (tool project)"
                  "|tool (Model project)|tool (tool project)|util");

  // The settings come from the first in the list, a build from the
  // project that the workspace lists first; the full name selects one.
  const project::Scheme *scheme =
      container.findScheme("Common", /*build=*/false);
  REQUIRE(scheme);
  CHECK_EQ(scheme->containerPath, dir + "/model/Model.xcodeproj");
  scheme = container.findScheme("Common", /*build=*/true);
  REQUIRE(scheme);
  CHECK_EQ(scheme->containerPath, dir + "/tool/tool.xcodeproj");
  scheme = container.findScheme("Common (Model project)", /*build=*/true);
  REQUIRE(scheme);
  CHECK_EQ(scheme->containerPath, dir + "/model/Model.xcodeproj");
}

TEST("schemes are sorted without regard to case, lower case first") {
  // Measured with -list: a A b B c1 C2.
  const std::string dir = ut::tmpDir();
  harness::copyProject("tool");
  REQUIRE(ut::writeFile(dir + "/tool/tool.xcodeproj/xcshareddata/xcschemes/"
                              "Zed.xcscheme", "<Scheme/>"));

  for (const char *name : {"B", "a", "C2", "c1", "tool"})
    REQUIRE(ut::writeFile(dir + "/tool/tool.xcodeproj/xcshareddata/xcschemes/" +
                              name + ".xcscheme", "<Scheme/>"));

  // "A" and "b" are schemes of the user: the file system of macOS may not
  // hold them beside "a" and "B".
  for (const char *name : {"A", "b"})
    REQUIRE(ut::writeFile(dir + "/tool/tool.xcodeproj/xcuserdata/"
                                "tester.xcuserdatad/xcschemes/" +
                              name + ".xcscheme", "<Scheme/>"));

  project::Container container;
  std::string error;
  REQUIRE(project::openContainer(dir + "/tool/tool.xcodeproj", "tester",
                                 container, error));
  std::string names;

  for (const project::Scheme &scheme : container.schemes)
    names += (names.empty() ? "" : " ") + scheme.name;

  // The target tool gets its own scheme besides the shared one of its
  // name; Apple's -list shows "tool" twice (measured with m3-wsonly).
  CHECK_EQ(names, "a A b B c1 C2 tool tool Zed");
  const project::Scheme *tool = container.findScheme("tool", /*build=*/true);
  REQUIRE(tool);
  CHECK(tool->shared);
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
                      " contains 2 projects, including multiple projects "
                      "with the current extension (.xcodeproj). Specify the "
                      "project to use with the -project option.");
  CHECK(!project::findContainer(dir + "/none", path, error));
  CHECK_EQ(error, "cannot read the directory " + dir + "/none");
}

TEST("a build names only projects, and several workspaces are reported") {
  const std::string dir = ut::tmpDir();
  std::string path;
  std::string error;
  bool ambiguous = true;
  CHECK(!project::findContainer(dir, path, error, /*buildMessage=*/true,
                                &ambiguous));
  CHECK(!ambiguous);
  CHECK_EQ(error, "The directory " + dir +
                      " does not contain an Xcode project.");

  // Measured with a workspace on its own and with two (two-ws).
  REQUIRE(ut::writeFile(dir + "/W.xcworkspace/contents.xcworkspacedata",
                        ""));
  REQUIRE(project::findContainer(dir, path, error, /*buildMessage=*/true,
                                 &ambiguous));
  CHECK_EQ(path, dir + "/W.xcworkspace");

  REQUIRE(ut::writeFile(dir + "/V.xcworkspace/contents.xcworkspacedata",
                        ""));
  CHECK(!project::findContainer(dir, path, error, /*buildMessage=*/true,
                                &ambiguous));
  CHECK(ambiguous);
  CHECK_EQ(error, "The directory " + dir + " contains 2 workspaces. Specify "
                  "the workspace to use with the -workspace option.");

  // A build without -scheme in a directory with only workspaces (measured
  // with one workspace).
  CHECK(!project::findContainer(dir, path, error, /*buildMessage=*/true,
                                &ambiguous, /*projectsOnly=*/true));
  CHECK(!ambiguous);
  CHECK_EQ(error, "The directory " + dir +
                      " does not contain an Xcode project.");
}

TEST("a target that a scheme file has gets no scheme of its own") {
  // Which references count was measured with Apple's xcodebuild 27.3.
  const std::string reference =
      "<BuildableReference BlueprintIdentifier='A0000000000000000000T001' "
      "BlueprintName='tool' "
      "ReferencedContainer='container:Model.xcodeproj'/>";
  const std::string runnable =
      "<BuildableProductRunnable>" + reference + "</BuildableProductRunnable>";
  const std::string build =
      "<BuildAction><BuildActionEntries><BuildActionEntry ";
  const std::string buildEnd =
      "</BuildActionEntry></BuildActionEntries></BuildAction>";
  const struct {
    std::string action;
    const char *names;
  } cases[] = {
      {build + "buildForRunning='YES'>" + reference + buildEnd, "all S util"},
      {"<TestAction><Testables><TestableReference skipped='YES'>" + reference +
           "</TestableReference></Testables></TestAction>",
       "all S util"},
      {"<LaunchAction>" + runnable + "</LaunchAction>", "all S util"},
      {"<ProfileAction>" + runnable + "</ProfileAction>", "all S util"},
      // Entries that are built for nothing and macro expansions do not count.
      {build + "buildForRunning='NO'>" + reference + buildEnd,
       "all S tool util"},
      {"<LaunchAction><MacroExpansion>" + reference +
           "</MacroExpansion></LaunchAction>",
       "all S tool util"},
      // The reference names another project.
      {build + "buildForRunning='YES'><BuildableReference "
               "BlueprintName='tool' "
               "ReferencedContainer='container:Other.xcodeproj'/>" +
           buildEnd,
       "all S tool util"},
  };

  harness::copyProject("model");
  const std::string path = ut::tmpDir() + "/model/Model.xcodeproj";
  // Without its productReference, the tool is not a runnable product.
  std::string text;
  REQUIRE(ut::readFile(path + "/project.pbxproj", text));
  const std::string original = text;
  const size_t pos = text.find("productReference = ");
  REQUIRE(pos != std::string::npos);
  text.erase(pos, text.find(';', pos) + 1 - pos);
  REQUIRE(ut::writeFile(path + "/project.pbxproj", text));

  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
    ut::Context context("case " + std::to_string(i));
    REQUIRE(ut::writeFile(path + "/xcshareddata/xcschemes/S.xcscheme",
                          "<Scheme>" + cases[i].action + "</Scheme>"));
    project::Container container;
    std::string error;
    REQUIRE(project::openContainer(path, "tester", container, error));
    std::string names;

    for (const project::Scheme &scheme : container.schemes)
      names += (names.empty() ? "" : " ") + scheme.listName;

    CHECK_EQ(names, cases[i].names);
  }

  // Building or testing a program is not enough, running it is.
  REQUIRE(ut::writeFile(path + "/project.pbxproj", original));
  const char *const programNames[] = {"all S tool util", "all S tool util",
                                      "all S util", "all S util"};

  for (size_t i = 0; i < 4; ++i) {
    ut::Context context("program, case " + std::to_string(i));
    REQUIRE(ut::writeFile(path + "/xcshareddata/xcschemes/S.xcscheme",
                          "<Scheme>" + cases[i].action + "</Scheme>"));
    project::Container container;
    std::string error;
    REQUIRE(project::openContainer(path, "tester", container, error));
    std::string names;

    for (const project::Scheme &scheme : container.schemes)
      names += (names.empty() ? "" : " ") + scheme.listName;

    CHECK_EQ(names, programNames[i]);
  }
}

TEST("a scheme reference by ID or by name") {
  const struct {
    const char *id, *name, *names;
  } cases[] = {
      {"A0000000000000000000T001", "other", "all S util"},
      {"FFFF", "tool", "all S util"},
      // The ID is that of the target util.
      {"A0000000000000000000T002", "tool", "all S tool"},
      {"FFFF", "other", "all S tool util"},
  };

  harness::copyProject("model");
  const std::string path = ut::tmpDir() + "/model/Model.xcodeproj";

  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
    ut::Context context("case " + std::to_string(i));
    REQUIRE(ut::writeFile(
        path + "/xcshareddata/xcschemes/S.xcscheme",
        std::string("<Scheme><LaunchAction><BuildableProductRunnable>"
                    "<BuildableReference BlueprintIdentifier='") +
            cases[i].id + "' BlueprintName='" + cases[i].name +
            "' ReferencedContainer='container:Model.xcodeproj'/>"
            "</BuildableProductRunnable></LaunchAction></Scheme>"));
    project::Container container;
    std::string error;
    REQUIRE(project::openContainer(path, "tester", container, error));
    std::string names;

    for (const project::Scheme &scheme : container.schemes)
      names += (names.empty() ? "" : " ") + scheme.listName;

    CHECK_EQ(names, cases[i].names);
  }
}
