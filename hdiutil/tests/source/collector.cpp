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

#include "common/base/platform/attributes.h"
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

TEST("collecting stops when the metadata passes its limit") {
  const std::string dir = ut::tmpDir();

  for (char name = 'a'; name < 'e'; ++name)
    REQUIRE(ut::writeFile(dir + "/" + std::string(100, name), ""));

  source::CollectOptions options;
  options.sources.push_back(dir);
  options.metadataLimit = 300;
  source::Collection collection;
  std::string error;
  CHECK(!source::collect(options, collection, error));
  CHECK_EQ(error,
           "the names and attributes need more than 300 bytes of memory");

  options.metadataLimit = 1000;
  REQUIRE(source::collect(options, collection, error));

  if (platform::writeEntryAttribute(dir + "/" + std::string(100, 'a'), "value",
                                    std::vector<uint8_t>(1000, 1)))
    CHECK(!source::collect(options, collection, error));
}

// Linux has no attributes for the users on links.
TEST("the Finder information of a symbolic link is kept") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::makeSymlink("nowhere", dir + "/link"));
  const std::vector<uint8_t> info(32, 1);

  if (!platform::writeEntryAttribute(dir + "/link", "com.apple.FinderInfo",
                                     info))
    SKIP("no extended attributes of links here");

  const source::Collection collection = collectFolder(dir);
  REQUIRE(collection.entries.size() == 2);
  CHECK(collection.entries[1].finderInfo == info);
}

TEST("a large attribute that changed is not read") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/file", "data"));
  std::vector<uint8_t> value(3900, 1);

  if (!platform::writeEntryAttribute(dir + "/file", "large", value))
    SKIP("no extended attributes here");

  const source::Collection collection = collectFolder(dir);
  REQUIRE(collection.entries.size() == 2);
  REQUIRE(collection.entries[1].attributes.size() == 1);
  // Of the same size as before.
  value.back() = 2;
  REQUIRE(platform::writeEntryAttribute(dir + "/file", "large", value));
  uint8_t buffer[16];
  std::string error;
  CHECK(!collection.entries[1].attributes[0].value->read(0, buffer,
                                                         sizeof(buffer),
                                                         error));
  CHECK_EQ(error,
           dir + "/file: large changed while the image was made");
}

// The value is too large to be kept, but it is read into memory.
TEST("an attribute that passes the metadata limit is not read") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/file", "data"));

  if (!platform::writeEntryAttribute(dir + "/file", "com.apple.ResourceFork",
                                     std::vector<uint8_t>(3900, 1)))
    SKIP("no extended attributes here");

  source::CollectOptions options;
  options.sources.push_back(dir);
  options.metadataLimit = 1000;
  source::Collection collection;
  std::string error;
  CHECK(!source::collect(options, collection, error));
  CHECK_EQ(error, dir + "/file: com.apple.ResourceFork: the names and "
                        "attributes need more than 1000 bytes of memory");
}
