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
 *  exception for OpenSSL; see hdiutil/COPYING.                       *
 ***********************************************************************/

#include "source/collector.h"

#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Collects the folder 'path'.
source::Collection collectFolder(const std::string &path) {
  source::CollectOptions options;
  options.sources.push_back(path);
  source::Collection collection;
  std::string error;
  REQUIRE(source::collect(options, collection, error));
  return collection;
}

} // unnamed namespace

TEST("an empty file is checked against its state when it was collected") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/empty", ""));
  const source::Collection collection = collectFolder(dir);
  std::string error;
  REQUIRE(source::checkEmptyFiles(collection, error));

  REQUIRE(ut::writeFile(dir + "/empty", "new"));
  CHECK(!source::checkEmptyFiles(collection, error));
  CHECK_EQ(error,
           dir + "/empty: the file changed while the image was made");
}
