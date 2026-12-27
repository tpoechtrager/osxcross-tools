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

#include "common/formats/package/resources.h"

#include <sys/stat.h>

#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string makeFolder() {
  const std::string root = ut::tmpDir() + "/resources";
  ut::removeAll(root);

  for (const char *folder : {"/en.lproj", "/German.lproj", "/sub"})
    REQUIRE(ut::makeDirs(root + folder));

  for (const char *file :
       {"/welcome.txt", "/en.lproj/license.txt", "/German.lproj/license.txt",
        "/en.lproj/Localizable.strings", "/sub/conclusion.txt",
        "/unused.txt", "/Localizable.strings"})
    REQUIRE(ut::writeFile(root + file, file));

  return root;
}

std::vector<std::string> names(const std::vector<package::Resource> &list) {
  std::vector<std::string> result;

  for (const package::Resource &resource : list)
    result.push_back(resource.name);

  return result;
}

std::string findError(const std::string &root,
                      std::vector<std::string> references) {
  std::vector<package::Resource> resources;
  std::string error;
  CHECK(!package::findResources(root, references, resources, error));
  return error;
}

} // unnamed namespace

TEST("named files and Localizable.strings are taken and flattened") {
  const std::string root = makeFolder();
  std::vector<std::string> references = {"welcome.txt", "license.txt",
                                         "sub/conclusion.txt", "license.txt"};
  std::vector<package::Resource> resources;
  std::string error;
  REQUIRE(package::findResources(root, references, resources, error));
  const std::vector<std::string> expected = {
      "conclusion.txt", "de.lproj/license.txt",
      "en.lproj/Localizable.strings", "en.lproj/license.txt", "welcome.txt"};
  CHECK(names(resources) == expected);
  const std::vector<std::string> rewritten = {"welcome.txt", "license.txt",
                                              "conclusion.txt",
                                              "license.txt"};
  CHECK(references == rewritten);
}

TEST("the names of language folders") {
  CHECK_EQ(package::getLanguageFolderName("English.lproj"),
           std::string("en.lproj"));
  CHECK_EQ(package::getLanguageFolderName("en_GB.lproj"),
           std::string("en-GB.lproj"));
  CHECK_EQ(package::getLanguageFolderName("zh_TW.lproj"),
           std::string("zh-Hant.lproj"));
  CHECK_EQ(package::getLanguageFolderName("Base.lproj"),
           std::string("base.lproj"));
  CHECK_EQ(package::getLanguageFolderName("sr-Latn-RS.lproj"),
           std::string("sr-Latn-RS.lproj"));
}

TEST("resources that cannot be taken are errors") {
  const std::string root = makeFolder();
  CHECK_CONTAINS(findError(root, {"missing.txt"}), "does not exist");
  CHECK_CONTAINS(findError(root, {"/etc/hosts"}), "not a path within");
  CHECK_CONTAINS(findError(root, {"../welcome.txt"}), "not a path within");
  CHECK_CONTAINS(findError(root, {"sub"}), "is not a file");
  REQUIRE(ut::writeFile(root + "/conclusion.txt", "x"));
  CHECK_CONTAINS(findError(root, {"conclusion.txt", "sub/conclusion.txt"}),
                 "would both be the resource conclusion.txt");
  REQUIRE(ut::makeDirs(root + "/de.lproj"));
  REQUIRE(ut::writeFile(root + "/de.lproj/license.txt", "x"));
  CHECK_CONTAINS(findError(root, {"license.txt"}),
                 "would both be the resource de.lproj/license.txt");
#ifndef _WIN32
  REQUIRE(ut::writeFile(ut::tmpDir() + "/elsewhere.txt", "x"));
  REQUIRE(ut::makeSymlink("../elsewhere.txt", root + "/link.txt"));
  CHECK_CONTAINS(findError(root, {"link.txt"}), "leads out of");
#endif
}

TEST("a resource that cannot be examined is an error, not a missing one") {
  // root reads every folder.
  if (platform::getUserId() == 0)
    return;

  const std::string root = makeFolder();
  const std::string folder = root + "/en.lproj";
  REQUIRE(chmod(folder.c_str(), 0) == 0);
  const std::string error = findError(root, {"welcome.txt"});
  REQUIRE(chmod(folder.c_str(), 0755) == 0);
  CHECK_CONTAINS(error, "cannot examine the resource");
}
