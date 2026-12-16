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


// The contents of header maps (src/graph/header-maps.h). The expected
// entries, and their order, are those of the header maps that Xcode 26.6
// wrote for the static-lib, framework and tool projects.

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "graph/header-maps.h"
#include "harness/program.h"
#include "test-framework/test.h"

namespace {

std::string dump(const graph::HeaderMap &map, const std::string &dir) {
  std::string text;

  for (const hmap::Entry &entry : map.entries) {
    std::string prefix = entry.prefix;

    if (prefix.compare(0, dir.size(), dir) == 0)
      prefix = "<dir>/" + prefix.substr(dir.size());

    text += entry.key + " -> " + prefix + entry.suffix + "\n";
  }

  return text;
}

std::vector<graph::HeaderMap> makeMaps(const std::string &name,
                                       const std::string &targetName,
                                       bool framework) {
  project::Project project;
  std::string error;
  REQUIRE(project::readProject(harness::projectDir(name) + "/" + name +
                                   ".xcodeproj",
                               project, error));
  const project::Target *target = project.findTarget(targetName);
  REQUIRE(target);

  std::map<std::string, graph::TargetProduct> products;
  products[target->id].productName = targetName;
  products[target->id].framework = framework;
  return graph::makeHeaderMaps(project, *target, products);
}

// The header maps of a target of a project with several targets; every
// target has its own name as product name.
std::vector<graph::HeaderMap> makeProjectMaps(const std::string &name,
                                              const std::string &targetName) {
  project::Project project;
  std::string error;
  REQUIRE(project::readProject(harness::projectDir(name) + "/" + name +
                                   ".xcodeproj",
                               project, error));
  const project::Target *target = project.findTarget(targetName);
  REQUIRE(target);

  std::map<std::string, graph::TargetProduct> products;

  for (const project::Target *each : project.getTargets()) {
    products[each->id].productName = each->name;
    products[each->id].framework =
        each->productType.find("framework") != std::string::npos;
  }

  return graph::makeHeaderMaps(project, *target, products);
}

} // unnamed namespace

TEST("the header maps are named after PRODUCT_NAME") {
  project::Project project;
  std::string error;
  REQUIRE(project::readProject(
      harness::projectDir("static-lib") + "/static-lib.xcodeproj", project,
      error));
  const project::Target *target = project.findTarget("mylib");
  REQUIRE(target);
  std::map<std::string, graph::TargetProduct> products;
  products[target->id].productName = "mylib-staging";
  products[target->id].framework = false;
  const std::vector<graph::HeaderMap> maps =
      graph::makeHeaderMaps(project, *target, products);
  REQUIRE(maps.size() == 6u);
  CHECK_EQ(maps[0].name, "mylib-staging-own-target-headers.hmap");
  CHECK_EQ(maps[5].name, "mylib-staging.hmap");
}

TEST("the header maps of a static library") {
  const std::vector<graph::HeaderMap> maps =
      makeMaps("static-lib", "mylib", /*framework=*/false);
  const std::string dir = harness::projectDir("static-lib") + "/";
  REQUIRE(maps.size() == 6u);
  CHECK_EQ(maps[0].name, "mylib-own-target-headers.hmap");
  CHECK_EQ(dump(maps[0], dir), "mylib.h -> mylib/mylib.h\n"
                               "internal.h -> <dir>/internal.h\n"
                               "mylib/internal.h -> <dir>/internal.h\n");
  CHECK_EQ(maps[1].name, "mylib-project-headers.hmap");
  CHECK_EQ(dump(maps[1], dir), "mylib.h -> mylib/mylib.h\n"
                               "internal.h -> <dir>/internal.h\n");
  CHECK_EQ(maps[2].name, "mylib-all-target-headers.hmap");
  CHECK_EQ(dump(maps[2], dir), "mylib/mylib.h -> <dir>/mylib.h\n");
  CHECK_EQ(maps[3].name, "mylib-all-non-framework-target-headers.hmap");
  CHECK_EQ(dump(maps[3], dir), "mylib/mylib.h -> <dir>/mylib.h\n");
  CHECK_EQ(maps[4].name, "mylib-generated-files.hmap");
  CHECK(maps[4].entries.empty());
  CHECK_EQ(maps[5].name, "mylib.hmap");
  CHECK(maps[5].entries.empty());
}

TEST("the header maps of a framework") {
  const std::vector<graph::HeaderMap> maps =
      makeMaps("framework", "MyFW", /*framework=*/true);
  const std::string dir = harness::projectDir("framework") + "/";
  CHECK_EQ(dump(maps[0], dir), "MyFW.h -> MyFW/MyFW.h\n"
                               "MyThing.h -> MyFW/MyThing.h\n"
                               "MyPrivate.h -> MyFW/MyPrivate.h\n");
  CHECK_EQ(dump(maps[2], dir), "MyFW/MyFW.h -> <dir>/MyFW.h\n"
                               "MyFW/MyThing.h -> <dir>/MyThing.h\n"
                               "MyFW/MyPrivate.h -> <dir>/MyPrivate.h\n");
  CHECK(maps[3].entries.empty());
}

// Xcode 26.6 wrote these maps for the header-maps project (a framework HM
// with headers in four groups). The project headers are in the order of the
// groups, the own target headers in the order of the Headers phase, the
// exported ones first.
TEST("the header maps of a framework with headers in several groups") {
  const std::vector<graph::HeaderMap> maps =
      makeProjectMaps("header-maps", "HM");
  const std::string dir = harness::projectDir("header-maps") + "/Sources/";
  CHECK_EQ(dump(maps[0], dir), "Widget.h -> HM/Widget.h\n"
                               "HM.h -> HM/HM.h\n"
                               "HMPrivate.h -> HM/HMPrivate.h\n"
                               "Detail.h -> <dir>/Core/Detail.h\n"
                               "HM/Detail.h -> <dir>/Core/Detail.h\n"
                               "Helper.h -> <dir>/Util/Helper.h\n"
                               "HM/Helper.h -> <dir>/Util/Helper.h\n");
  CHECK_EQ(dump(maps[1], dir), "Widget.h -> HM/Widget.h\n"
                               "Detail.h -> <dir>/Core/Detail.h\n"
                               "Helper.h -> <dir>/Util/Helper.h\n"
                               "HM.h -> HM/HM.h\n"
                               "HMPrivate.h -> HM/HMPrivate.h\n");
  CHECK_EQ(dump(maps[2], dir), "HM/Widget.h -> <dir>/Core/Widget.h\n"
                               "HM/HM.h -> <dir>/Public/HM.h\n"
                               "HM/HMPrivate.h -> <dir>/Private/HMPrivate.h\n");
  CHECK(maps[3].entries.empty());
  CHECK(maps[4].entries.empty());
  CHECK(maps[5].entries.empty());
}

// header-maps-dup is header-maps with a project header Internal/Widget.h
// before the public Core/Widget.h in the Headers phase. Xcode 26.6 mapped
// "Widget.h" to the public header and had no "HM/Widget.h" for the project
// header; the same with the project header after the public one, and in
// SDL3, whose SDL.h includes <SDL3/SDL_dialog.h> next to a project header
// src/dialog/SDL_dialog.h. Adding the exported headers first also gives
// colliding entries the buckets of Xcode's map (measured with SDL3).
TEST("a project header with the name of a public header") {
  const std::vector<graph::HeaderMap> maps =
      makeProjectMaps("header-maps-dup", "HM");
  const std::string dir =
      harness::projectDir("header-maps-dup") + "/Sources/";
  CHECK_EQ(dump(maps[0], dir), "Widget.h -> HM/Widget.h\n"
                               "HM.h -> HM/HM.h\n"
                               "HMPrivate.h -> HM/HMPrivate.h\n"
                               "Widget.h -> <dir>/Internal/Widget.h\n"
                               "Detail.h -> <dir>/Core/Detail.h\n"
                               "HM/Detail.h -> <dir>/Core/Detail.h\n"
                               "Helper.h -> <dir>/Util/Helper.h\n"
                               "HM/Helper.h -> <dir>/Util/Helper.h\n");
  // The project headers keep the order of the groups, so there the project
  // header comes first and wins.
  CHECK_EQ(dump(maps[1], dir), "Widget.h -> <dir>/Internal/Widget.h\n"
                               "Widget.h -> HM/Widget.h\n"
                               "Detail.h -> <dir>/Core/Detail.h\n"
                               "Helper.h -> <dir>/Util/Helper.h\n"
                               "HM.h -> HM/HM.h\n"
                               "HMPrivate.h -> HM/HMPrivate.h\n");
}

// The multi-target project has a framework Core and a static library Util.
// Xcode wrote the same entries in the all-target maps of every target, with
// those of the target itself last (Core's map starts with Util).
TEST("the header maps of a project with a framework and a library") {
  const std::string dir = harness::projectDir("multi-target") + "/";
  const std::string core = "Core/Core.h -> <dir>/Core/Core.h\n";
  const std::string util = "Util/util.h -> <dir>/Util/util.h\n";
  const std::map<std::string, std::string> allTargets = {
      {"App", core + util}, {"Core", util + core}, {"Util", core + util}};

  for (const auto &expected : allTargets) {
    ut::Context context(expected.first);
    const std::vector<graph::HeaderMap> maps =
        makeProjectMaps("multi-target", expected.first);
    CHECK_EQ(dump(maps[1], dir), "Core.h -> Core/Core.h\n"
                                 "util.h -> Util/util.h\n");
    CHECK_EQ(dump(maps[2], dir), expected.second);
    CHECK_EQ(dump(maps[3], dir), "Util/util.h -> <dir>/Util/util.h\n");
    CHECK(maps[4].entries.empty());
    CHECK(maps[5].entries.empty());
  }

  CHECK_EQ(dump(makeProjectMaps("multi-target", "App")[0], dir), "");
  CHECK_EQ(dump(makeProjectMaps("multi-target", "Core")[0], dir),
           "Core.h -> Core/Core.h\n");
  CHECK_EQ(dump(makeProjectMaps("multi-target", "Util")[0], dir),
           "util.h -> Util/util.h\n");
}

TEST("the dependencies of a target come last in its all-target map") {
  // Measured with embed: an app that depends on FwA has FwC FwS FwA.
  // Here App depends only on Core; Util comes first although "util.h"
  // sorts after "Core.h".
  project::Project project;
  std::string error;
  const std::string dir = harness::projectDir("multi-target");
  REQUIRE(project::readProject(dir + "/multi-target.xcodeproj", project,
                               error));
  const project::Target *core = project.findTarget("Core");
  REQUIRE(core);
  project::Target &app = project.targetObjects[project.findTarget("App")->id];
  std::vector<std::string> kept;

  for (const std::string &id : app.dependencies) {
    if (project.targetDependencies[id].target == core->id)
      kept.push_back(id);
  }

  REQUIRE(kept.size() == 1u);
  app.dependencies = kept;
  std::map<std::string, graph::TargetProduct> products;

  for (const project::Target *each : project.getTargets())
    products[each->id].productName = each->name;

  const std::vector<graph::HeaderMap> maps =
      graph::makeHeaderMaps(project, app, products);
  CHECK_EQ(dump(maps[2], dir + "/"), "Util/util.h -> <dir>/Util/util.h\n"
                                     "Core/Core.h -> <dir>/Core/Core.h\n");
}

TEST("the targets of an all-target map are sorted by header path") {
  // Measured with m3-hmapdeps: Ab/z.h, App/apphdr.h, Mid/m.h, Zed/a.h in
  // this order, which the file names alone do not give. Here util.h is
  // renamed to A.h, which sorts before Core.h by name, but its folder
  // Util sorts after Core.
  project::Project project;
  std::string error;
  const std::string dir = harness::projectDir("multi-target");
  REQUIRE(project::readProject(dir + "/multi-target.xcodeproj", project,
                               error));
  project::Target &app = project.targetObjects[project.findTarget("App")->id];
  app.dependencies.clear();

  for (auto &ref : project.fileReferences) {
    if (ref.second.path == "util.h")
      ref.second.path = "A.h";
  }

  std::map<std::string, graph::TargetProduct> products;

  for (const project::Target *each : project.getTargets())
    products[each->id].productName = each->name;

  const std::vector<graph::HeaderMap> maps =
      graph::makeHeaderMaps(project, app, products);
  CHECK_EQ(dump(maps[2], dir + "/"), "Core/Core.h -> <dir>/Core/Core.h\n"
                                     "Util/A.h -> <dir>/Util/A.h\n");
}

TEST("a header that no target lists") {
  const std::vector<graph::HeaderMap> maps =
      makeMaps("tool", "tool", /*framework=*/false);
  const std::string dir = harness::projectDir("tool") + "/";
  CHECK(maps[0].entries.empty());
  CHECK_EQ(dump(maps[1], dir), "version.h -> <dir>/version.h\n");
  CHECK(maps[2].entries.empty());
}

// The written maps have the strings in the order of Xcode's: a key that
// is already in the map is left out.
TEST("the bytes of the project headers of the static library") {
  const std::vector<graph::HeaderMap> maps =
      makeMaps("static-lib", "mylib", /*framework=*/false);
  const std::string dir = harness::projectDir("static-lib") + "/";
  const std::string data = hmap::write(maps[1].entries);
  CHECK_EQ(ut::quoteBytes(data.substr(120)),
           ut::quoteBytes(std::string("\0mylib.h\0mylib/\0internal.h\0", 27) +
                          dir + std::string(1, '\0')));
}

TEST("header files") {
  project::FileReference ref;
  ref.lastKnownFileType = "sourcecode.c.h";
  CHECK(graph::isHeader(ref));
  ref.lastKnownFileType = "sourcecode.cpp.h";
  CHECK(graph::isHeader(ref));
  ref.lastKnownFileType = "sourcecode.c.c";
  ref.path = "x.h";
  CHECK(!graph::isHeader(ref));
  ref.lastKnownFileType.clear();
  CHECK(graph::isHeader(ref));
  ref.path = "x.hpp";
  CHECK(graph::isHeader(ref));
  ref.path = "x.c";
  CHECK(!graph::isHeader(ref));
}

// The header maps that Xcode 26.6 wrote for the framework Fw of the
// sync-folders project, whose headers are in a synchronized folder. The
// entries are compared as sets.
TEST("the header maps of a framework with a synchronized folder") {
  const std::vector<graph::HeaderMap> maps =
      makeProjectMaps("sync-folders", "Fw");
  const std::string dir = harness::projectDir("sync-folders") + "/";
  REQUIRE(maps.size() >= 3u);

  auto sorted = [&](const graph::HeaderMap &map) {
    std::string text = dump(map, dir);
    std::vector<std::string> lines;

    for (size_t at = 0; at < text.size();) {
      const size_t end = text.find('\n', at);
      lines.push_back(text.substr(at, end - at));
      at = end + 1;
    }

    std::sort(lines.begin(), lines.end());
    std::string result;

    for (const std::string &line : lines)
      result += line + "\n";

    return result;
  };

  CHECK_EQ(maps[0].name, "Fw-own-target-headers.hmap");
  CHECK_EQ(sorted(maps[0]), "Fw.h -> Fw/Fw.h\n"
                            "Fw/Proj.h -> <dir>/FwSrc/Proj.h\n"
                            "Priv.h -> Fw/Priv.h\n"
                            "Proj.h -> <dir>/FwSrc/Proj.h\n"
                            "SubPub.h -> Fw/SubPub.h\n");
  CHECK_EQ(maps[1].name, "Fw-project-headers.hmap");
  CHECK_EQ(sorted(maps[1]), "Fw.h -> Fw/Fw.h\n"
                            "Priv.h -> Fw/Priv.h\n"
                            "Proj.h -> <dir>/FwSrc/Proj.h\n"
                            "SubPub.h -> Fw/SubPub.h\n"
                            "app.h -> <dir>/AppSrc/app.h\n"
                            "helper.h -> <dir>/ToolSrc/helper.h\n");
  CHECK_EQ(maps[2].name, "Fw-all-target-headers.hmap");
  CHECK_EQ(sorted(maps[2]), "Fw/Fw.h -> <dir>/FwSrc/Fw.h\n"
                            "Fw/Priv.h -> <dir>/FwSrc/Priv.h\n"
                            "Fw/SubPub.h -> <dir>/FwSrc/sub/SubPub.h\n");
}
