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


// The graph of targets (src/graph/graph.h).

#include <string>
#include <vector>

#include "graph/graph.h"
#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string order(const graph::Graph &graph) {
  std::string text;

  for (size_t index : graph.order)
    text += (text.empty() ? "" : ",") + graph.nodes[index].target->name +
            (graph.nodes[index].requested ? "" : "*");

  return text;
}

project::Project parse(const std::string &objects,
                       const std::string &path = "/p/P.xcodeproj") {
  project::Project project;
  std::string error;
  REQUIRE(project::parseProject("{ rootObject = R; objects = {\n" + objects +
                                    "}; }",
                                path, project, error));
  return project;
}

// A native target T<name> with a Frameworks phase and dependencies.
std::string target(const std::string &name, const std::string &deps,
                   const std::string &linked = std::string()) {
  return "T" + name + " = { isa = PBXNativeTarget; name = " + name +
         "; productReference = F" + name + "; buildPhases = (P" + name +
         "); dependencies = (" + deps + "); };\n" + "F" + name +
         " = { isa = PBXFileReference; path = lib" + name +
         ".a; sourceTree = BUILT_PRODUCTS_DIR; };\n" + "P" + name +
         " = { isa = PBXFrameworksBuildPhase; files = (" + linked + "); };\n";
}

} // unnamed namespace

TEST("explicit dependencies come first") {
  std::vector<project::Project> projects(1);
  std::string error;
  REQUIRE(project::readProject(
      harness::projectDir("model") + "/Model.xcodeproj", projects[0], error));
  const project::Project &p = projects[0];

  graph::Graph g;
  REQUIRE(graph::buildGraph({{&p, p.findTarget("all")}}, projects,
                            /*implicitDependencies=*/false, g, error));
  CHECK_EQ(order(g), "util*,tool*,all");

  REQUIRE(graph::buildGraph({{&p, p.findTarget("tool")},
                             {&p, p.findTarget("util")}},
                            projects, /*implicitDependencies=*/false, g,
                            error));
  CHECK_EQ(order(g), "util,tool");
  CHECK(g.warnings.empty());
}

TEST("independent targets in descending order of their names") {
  // As Apple's xcodebuild 26.6 built m6-err2 and m6-err3 with -alltargets
  // and -jobs 1; a dependency still comes before its dependent.
  std::vector<project::Project> projects(1);
  projects[0] = parse("R = { isa = PBXProject; targets = (Tgood1, Tbad,"
                      " Tgood2, Tgood3); };\n" +
                      target("good1", "") + target("bad", "") +
                      target("good2", "") + target("good3", "D") +
                      "D = { isa = PBXTargetDependency; target = Tbad; };\n");
  const project::Project &p = projects[0];
  std::string error;
  graph::Graph g;
  REQUIRE(graph::buildGraph({{&p, p.findTarget("good1")},
                             {&p, p.findTarget("bad")},
                             {&p, p.findTarget("good2")},
                             {&p, p.findTarget("good3")}},
                            projects, /*implicitDependencies=*/false, g,
                            error));
  CHECK_EQ(order(g), "bad,good3,good2,good1");
}

TEST("implicit dependencies through the Frameworks phase") {
  std::vector<project::Project> projects = {parse(
      "R = { isa = PBXProject; targets = (Tapp, Tlib, Tbase); };\n" +
      target("app", "", "Bapp") + target("lib", "", "Blib") +
      target("base", "") +
      "Bapp = { isa = PBXBuildFile; fileRef = Flib; };\n"
      "Blib = { isa = PBXBuildFile; fileRef = Fbase; };\n")};
  const project::Project &p = projects[0];
  graph::Graph g;
  std::string error;

  REQUIRE(graph::buildGraph({{&p, p.findTarget("app")}}, projects,
                            /*implicitDependencies=*/false, g, error));
  CHECK_EQ(order(g), "app");

  REQUIRE(graph::buildGraph({{&p, p.findTarget("app")}}, projects,
                            /*implicitDependencies=*/true, g, error));
  CHECK_EQ(order(g), "base*,lib*,app");
}

TEST("a linked product names its own target") {
  // Two targets whose product is libcore.a, as for two platforms (IGListKit,
  // built with Xcode 27.3).
  const auto library = [](const std::string &name) {
    return "T" + name + " = { isa = PBXNativeTarget; name = " + name +
           "; productReference = F" + name + "; };\nF" + name +
           " = { isa = PBXFileReference; path = libcore.a; "
           "sourceTree = BUILT_PRODUCTS_DIR; };\n";
  };
  std::vector<project::Project> projects = {parse(
      "R = { isa = PBXProject; targets = (Tapp, Tios, Tmac); };\n" +
      target("app", "", "Bapp") + library("ios") + library("mac") +
      "Bapp = { isa = PBXBuildFile; fileRef = Fmac; };\n")};
  const project::Project &p = projects[0];
  graph::Graph g;
  std::string error;
  REQUIRE(graph::buildGraph({{&p, p.findTarget("app")}}, projects,
                            /*implicitDependencies=*/true, g, error));
  CHECK_EQ(order(g), "mac*,app");
}

TEST("dependencies on targets of another project") {
  const std::string dir = ut::tmpDir();
  std::vector<project::Project> projects = {
      parse("R = { isa = PBXProject; targets = (Tapp); };\n" +
                target("app", "D", "B") +
                "D = { isa = PBXTargetDependency; targetProxy = X; };\n"
                "X = { isa = PBXContainerItemProxy; containerPortal = L;"
                " proxyType = 1; remoteGlobalIDString = Tlib;"
                " remoteInfo = lib; };\n"
                "L = { isa = PBXFileReference; path = Lib/Lib.xcodeproj;"
                " sourceTree = SOURCE_ROOT; };\n"
                "B = { isa = PBXBuildFile; fileRef = RP; };\n"
                "RP = { isa = PBXReferenceProxy; path = libother.a;"
                " remoteRef = Y; sourceTree = BUILT_PRODUCTS_DIR; };\n"
                "Y = { isa = PBXContainerItemProxy; containerPortal = L;"
                // As Xcode writes it: the ID of the product, and a remoteInfo
                // that no target has as its name any more.
                " proxyType = 2; remoteGlobalIDString = Fother;\n"
                " remoteInfo = renamed; };\n",
            dir + "/App.xcodeproj"),
      parse("R = { isa = PBXProject; targets = (Tlib, Tother); };\n" +
                target("lib", "") + target("other", ""),
            dir + "/Lib/Lib.xcodeproj")};
  REQUIRE(ut::writeFile(dir + "/Lib/Lib.xcodeproj/project.pbxproj", ""));
  REQUIRE(ut::writeFile(dir + "/App.xcodeproj/project.pbxproj", ""));

  graph::Graph g;
  std::string error;
  REQUIRE(graph::buildGraph({{&projects[0], projects[0].findTarget("app")}},
                            projects, /*implicitDependencies=*/true, g,
                            error));
  CHECK_EQ(order(g), "lib*,other*,app");
  CHECK_EQ(g.nodes[g.order[0]].project, &projects[1]);
}

TEST("dependencies that cannot be found are reported") {
  std::vector<project::Project> projects = {
      parse("R = { isa = PBXProject; targets = (Tapp); };\n" +
            target("app", "D") +
            "D = { isa = PBXTargetDependency; targetProxy = X; };\n"
            "X = { isa = PBXContainerItemProxy; containerPortal = L;"
            " remoteGlobalIDString = Tlib; };\n"
            "L = { isa = PBXFileReference; path = Gone.xcodeproj;"
            " sourceTree = SOURCE_ROOT; };\n")};
  graph::Graph g;
  std::string error;
  REQUIRE(graph::buildGraph({{&projects[0], projects[0].findTarget("app")}},
                            projects, /*implicitDependencies=*/false, g,
                            error));
  CHECK_EQ(order(g), "app");
  REQUIRE(g.warnings.size() == 1u);
  CHECK_EQ(g.warnings[0], "target 'app': cannot find the dependency D");
}

TEST("a cycle of dependencies is an error") {
  std::vector<project::Project> projects = {
      parse("R = { isa = PBXProject; targets = (Ta, Tb); };\n" +
            target("a", "Db") + target("b", "Da") +
            "Da = { isa = PBXTargetDependency; target = Ta; };\n"
            "Db = { isa = PBXTargetDependency; target = Tb; };\n")};
  graph::Graph g;
  std::string error;
  CHECK(!graph::buildGraph({{&projects[0], projects[0].findTarget("a")}},
                           projects, /*implicitDependencies=*/false, g,
                           error));
  CHECK_EQ(error, "The target 'a' depends on itself through its "
                  "dependencies.");
}

TEST("the phases of a target in their order") {
  project::Project p;
  std::string error;
  REQUIRE(project::readProject(
      harness::projectDir("model") + "/Model.xcodeproj", p, error));
  const std::vector<const project::BuildPhase *> phases =
      graph::getPhases(p, *p.findTarget("tool"));
  REQUIRE(phases.size() == 4u);
  CHECK_EQ(phases[0]->type, project::SHELL_SCRIPT);
  CHECK_EQ(phases[3]->type, project::COPY_FILES);
}
