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

#include "common/formats/package/package-search.h"

#include <string>
#include <vector>

#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Folders first/ and second/ with a.pkg, "b c.pkg" and a link out of one.
std::string makeFolders() {
  const std::string root = ut::tmpDir() + "/search";
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root + "/first"));
  REQUIRE(ut::makeDirs(root + "/second"));
  REQUIRE(ut::writeFile(root + "/first/a.pkg", "1"));
  REQUIRE(ut::writeFile(root + "/second/a.pkg", "2"));
  REQUIRE(ut::writeFile(root + "/second/b c.pkg", "3"));
  REQUIRE(ut::writeFile(root + "/outside.pkg", "4"));
  return root;
}

// The path that the URL gives, or the error.
std::string search(const std::string &url, const std::string &root) {
  std::string path, error;

  if (!package::findPackage(url, {root + "/none", root + "/first",
                                  root + "/second"},
                            path, error))
    return error;

  return path.substr(root.size() + 1);
}

} // unnamed namespace

TEST("only the file name of a URL is searched, in the folders in order") {
  const std::string root = makeFolders();
  CHECK_EQ(search("a.pkg", root), std::string("first/a.pkg"));
  CHECK_EQ(search("#a.pkg", root), std::string("first/a.pkg"));
  CHECK_EQ(search("file:./a.pkg", root), std::string("first/a.pkg"));
  CHECK_EQ(search("sub/../other/a.pkg", root), std::string("first/a.pkg"));
  CHECK_EQ(search("http://host/path/a.pkg?x=1", root),
           std::string("first/a.pkg"));
  CHECK_EQ(search(" b%20c.pkg\n", root), std::string("second/b c.pkg"));
}

TEST("URLs that name no file of a package folder are refused") {
  const std::string root = makeFolders();
  CHECK_CONTAINS(search("/etc/a.pkg", root), "does not name a file");
  CHECK_CONTAINS(search("file:///etc/a.pkg", root), "does not name a file");
  CHECK_CONTAINS(search("x/..%2Fa.pkg", root), "does not name a file");
  CHECK_CONTAINS(search("%2e%2e", root), "does not name a file");
  CHECK_CONTAINS(search("missing.pkg", root),
                 "no package found for distribution URL \"missing.pkg\"");
#ifndef _WIN32
  REQUIRE(ut::makeSymlink("../outside.pkg", root + "/first/link.pkg"));
  CHECK_CONTAINS(search("link.pkg", root), "leads out of its folder");
#endif
}
