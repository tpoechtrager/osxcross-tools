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

#include "common/formats/package/paths.h"

#include <climits>

#include <unistd.h>

#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("an output path needs a directory and names no link or directory") {
  const std::string folder = ut::tmpDir() + "/output-paths";
  ut::removeAll(folder);
  REQUIRE(ut::makeDirs(folder + "/sub"));
  REQUIRE(symlink("sub", (folder + "/link").c_str()) == 0);

  CHECK_EQ(package::getOutputDirectory(folder + "/a.pkg"), folder);
  CHECK_EQ(package::getOutputDirectory("a.pkg"), ".");
  CHECK(package::checkOutputPath(folder + "/a.pkg") == package::OUTPUT_USABLE);
  CHECK(package::checkOutputPath(folder + "/no/a.pkg") ==
        package::OUTPUT_WITHOUT_DIRECTORY);
  CHECK(package::checkOutputPath(folder + "/sub") ==
        package::OUTPUT_IS_DIRECTORY);
  CHECK(package::checkOutputPath(folder + "/link") ==
        package::OUTPUT_IS_SYMLINK);
}

TEST("a packed folder must not hold the output") {
  const std::string folder = ut::tmpDir() + "/packed-paths";
  ut::removeAll(folder);
  REQUIRE(ut::makeDirs(folder + "/root/deep"));
  ut::writeFile(folder + "/file", "x");

  CHECK(package::checkPackedFolder(folder + "/root", folder + "/a.pkg") ==
        package::FOLDER_USABLE);
  CHECK(package::checkPackedFolder(folder + "/root",
                                   folder + "/root/deep/a.pkg") ==
        package::FOLDER_HOLDS_OUTPUT);
  CHECK(package::checkPackedFolder(folder + "/none", folder + "/a.pkg") ==
        package::FOLDER_MISSING);
  CHECK(package::checkPackedFolder(folder + "/file", folder + "/a.pkg") ==
        package::FOLDER_NOT_DIRECTORY);
}

TEST("a packed folder holds an output far below it") {
  const std::string root = ut::tmpDir() + "/packed-deep";
  ut::removeAll(root);
  std::string deep = root;

  // So deep that "/.." for each folder would pass the limit of a path.
  while (deep.size() + 100 < PATH_MAX)
    deep += "/d";

  REQUIRE(ut::makeDirs(deep));
  CHECK(package::checkPackedFolder(root, deep + "/a.pkg") ==
        package::FOLDER_HOLDS_OUTPUT);
  ut::removeAll(root);
}
