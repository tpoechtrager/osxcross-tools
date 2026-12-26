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
                    std::string &refusal) {
    if (entry.name != "c")
      return true;

    refusal = "no " + entry.info.path;
    return false;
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
