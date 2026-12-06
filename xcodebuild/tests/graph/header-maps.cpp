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

#include <map>
#include <string>
#include <vector>

#include "framework/test.h"
#include "graph/header-maps.h"
#include "harness/program.h"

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

} // unnamed namespace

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
                               "internal.h -> <dir>/internal.h\n"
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
