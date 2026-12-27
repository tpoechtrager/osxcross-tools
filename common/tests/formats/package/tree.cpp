/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/


#include "common/formats/package/tree.h"

#include <sys/stat.h>
#include <unistd.h>

#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string makeTree(const std::string &name) {
  const std::string root = ut::tmpDir() + "/" + name;
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root + "/b/c"));
  REQUIRE(ut::writeFile(root + "/a", "1"));
  REQUIRE(ut::writeFile(root + "/b/c/d", "22"));
  REQUIRE(ut::writeFile(root + "/b/z", "333"));
  REQUIRE(ut::makeSymlink("a", root + "/link"));
  return root;
}

} // unnamed namespace

TEST("a tree is collected in order with parents and counts") {
  const std::string root = makeTree("package-tree");
  package::Tree tree;
  std::string refusal, error;
  REQUIRE(package::collectTree(root, package::TreeRules(), tree, refusal,
                               error));
  const std::vector<package::Entry> &entries = tree.entries;
  REQUIRE(entries.size() == 7);
  const char *const paths[] = {"", "a", "b", "b/c", "b/c/d", "b/z", "link"};
  const char *const names[] = {"", "a", "b", "c", "d", "z", "link"};
  const size_t parents[] = {package::NoParent, 0, 0, 2, 3, 2, 0};
  const uint32_t counts[] = {3, 0, 2, 1, 0, 0, 0};

  for (size_t i = 0; i < entries.size(); ++i) {
    CHECK_EQ(entries[i].info.path, paths[i]);
    CHECK_EQ(entries[i].name, names[i]);
    CHECK_EQ(entries[i].parent, parents[i]);
    CHECK_EQ(entries[i].diskEntries, counts[i]);
  }

  CHECK_EQ(entries[6].info.link, "a");
  platform::FileReader reader;
  REQUIRE(package::openEntry(tree, 4, reader));
  CHECK_EQ(reader.getSize(), 2u);
}

TEST("a refused entry or too many entries stop the collection") {
  const std::string root = makeTree("package-tree-refused");
  package::Tree tree;
  std::string refusal, error;
  package::TreeRules rules;
  rules.accept = [](const package::Tree &, const package::Entry &entry,
                    std::string &reason) {
    if (entry.name != "c")
      return package::TAKE;

    reason = "no " + entry.info.path;
    return package::REFUSE;
  };
  CHECK(!package::collectTree(root, rules, tree, refusal, error));
  CHECK_EQ(refusal, "no b/c");
  CHECK_EQ(error, "");

  rules.accept = nullptr;
  rules.maxEntries = 5;
  CHECK(!package::collectTree(root, rules, tree, refusal, error));
  CHECK_EQ(error, "too many entries");
  rules.maxEntries = 6;
  CHECK(package::collectTree(root, rules, tree, refusal, error));
  CHECK(!package::collectTree(root + "/missing", rules, tree, refusal,
                              error));
  CHECK_CONTAINS(error, root + "/missing: ");
}

TEST("filters leave out entries and the directories they empty") {
  const std::string root = makeTree("package-tree-filtered");
  REQUIRE(ut::makeDirs(root + "/empty"));
  REQUIRE(ut::makeDirs(root + "/e/.git/x"));
  REQUIRE(ut::makeDirs(root + "/f/g"));
  REQUIRE(ut::writeFile(root + "/f/g/.DS_Store", ""));
  REQUIRE(ut::writeFile(root + "/b/.gitignore", ""));
  package::TreeRules rules;
  rules.filters.resize(2);
  REQUIRE(rules.filters[0].compile(package::DefaultTreeFilter));
  REQUIRE(rules.filters[1].compile("^\\./b/c$"));
  package::Tree tree;
  std::string refusal, error;
  REQUIRE(package::collectTree(root, rules, tree, refusal, error));
  std::vector<std::string> paths;

  for (const package::Entry &entry : tree.entries) {
    paths.push_back(entry.info.path);

    if (entry.parent != package::NoParent)
      CHECK_EQ(tree.entries[entry.parent].info.path,
               entry.info.path.substr(
                   0, entry.info.path.size() -
                          std::min(entry.info.path.size(),
                                   entry.name.size() + 1)));
  }

  // "e" and "f" are empty because of the filter, "empty" was empty before.
  CHECK(paths == std::vector<std::string>(
                     {"", "a", "b", "b/.gitignore", "b/z", "empty", "link"}));
  CHECK_EQ(tree.entries[0].diskEntries, 6u);
  CHECK_EQ(tree.entries[2].diskEntries, 3u);

  rules.filters.resize(1);
  REQUIRE(rules.filters[0].compile("^\\.$"));
  CHECK(!package::collectTree(root, rules, tree, refusal, error));
  CHECK_EQ(refusal, "a filter leaves out the whole folder");
}

TEST("an entry can be left out with a warning") {
  const std::string root = makeTree("package-tree-left-out");
  package::TreeRules rules;
  rules.accept = [](const package::Tree &, const package::Entry &entry,
                    std::string &reason) {
    if (entry.name != "b")
      return package::TAKE;

    reason = "no b";
    return package::LEAVE_OUT;
  };
  package::Tree tree;
  std::string refusal, error;
  REQUIRE(package::collectTree(root, rules, tree, refusal, error));
  CHECK_EQ(tree.entries.size(), size_t(3));
  CHECK_EQ(tree.entries[0].diskEntries, 3u);
  CHECK(tree.warnings == std::vector<std::string>({"no b"}));
}

TEST("components are found as the file system resolves their paths") {
  const std::string root = ut::tmpDir() + "/resolve";
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root + "/work/App.app"));
  REQUIRE(ut::makeDirs(root + "/other/sub"));
  REQUIRE(ut::makeDirs(root + "/other/App.app"));
  REQUIRE(ut::makeSymlink("../other/sub", root + "/work/link"));
  package::ComponentLocations locations;
  std::string refusal, error;
  REQUIRE(package::locateComponents({root + "/work/link/../App.app/"},
                                    locations, refusal, error));
  CHECK_EQ(locations.root, platform::getRealPath(root + "/other"));
  CHECK(locations.paths == std::vector<std::string>(1, "App.app"));

  // Directly below "/".
  REQUIRE(package::locateComponents({"/dev"}, locations, refusal, error));
  CHECK_EQ(locations.root, std::string("/"));
  CHECK(locations.paths == std::vector<std::string>(1, "dev"));
}
