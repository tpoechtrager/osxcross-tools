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
 *  exception for OpenSSL; see common/COPYING.                        *
 ***********************************************************************/

#include "common/formats/diskimage/collector.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "common/base/platform/attributes.h"
#include "common/base/platform/tree.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Collects the folder 'path'.
diskimage::Collection collectFolder(const std::string &path) {
  diskimage::CollectOptions options;
  options.sources.push_back({path, true, ""});
  diskimage::Collection collection;
  std::string error;
  REQUIRE(diskimage::collect(options, collection, error));
  return collection;
}

void setTime(const std::string &path, long seconds, long nanoseconds) {
  struct timespec times[2];
  times[0].tv_sec = times[1].tv_sec = seconds;
  times[0].tv_nsec = times[1].tv_nsec = nanoseconds;
  REQUIRE(utimensat(AT_FDCWD, path.c_str(), times, 0) == 0);
}

} // unnamed namespace

TEST("an empty file is checked against its state when it was collected") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/empty", ""));
  const diskimage::Collection collection = collectFolder(dir);
  std::string error;
  REQUIRE(diskimage::checkEmptyFiles(collection, error));

  REQUIRE(ut::writeFile(dir + "/empty", "new"));
  CHECK(!diskimage::checkEmptyFiles(collection, error));
  CHECK_EQ(error,
           dir + "/empty: the file changed while the image was made");
}

TEST("collecting stops when the metadata passes its limit") {
  const std::string dir = ut::tmpDir();

  for (char name = 'a'; name < 'e'; ++name)
    REQUIRE(ut::writeFile(dir + "/" + std::string(100, name), ""));

  diskimage::CollectOptions options;
  options.sources.push_back({dir, true, ""});
  options.metadataLimit = 300;
  diskimage::Collection collection;
  std::string error;
  CHECK(!diskimage::collect(options, collection, error));
  CHECK_EQ(error,
           "the names and attributes need more than 300 bytes of memory");

  options.metadataLimit = 1000;
  REQUIRE(diskimage::collect(options, collection, error));

  if (platform::writeEntryAttribute(dir + "/" + std::string(100, 'a'), "value",
                                    std::vector<uint8_t>(1000, 1)))
    CHECK(!diskimage::collect(options, collection, error));
}

// Linux has no attributes for the users on links.
TEST("the Finder information of a symbolic link is kept") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::makeSymlink("nowhere", dir + "/link"));
  const std::vector<uint8_t> info(32, 1);

  if (!platform::writeEntryAttribute(dir + "/link", "com.apple.FinderInfo",
                                     info))
    SKIP("no extended attributes of links here");

  const diskimage::Collection collection = collectFolder(dir);
  REQUIRE(collection.entries.size() == 2);
  CHECK(collection.entries[1].finderInfo == info);
}

TEST("attributes that the file system does not embed are not kept") {
  const std::string dir = ut::tmpDir();
  const std::vector<uint8_t> value(3801, 1);

  for (const char *name : {"/a", "/b"}) {
    REQUIRE(ut::writeFile(dir + name, "data"));

    if (!platform::writeEntryAttribute(dir + name, "large", value))
      SKIP("no extended attributes here");
  }

  diskimage::CollectOptions options;
  options.sources.push_back({dir, true, ""});
  options.metadataLimit = 6000;
  diskimage::Collection collection;
  std::string error;
  CHECK(!diskimage::collect(options, collection, error));

  options.maxEmbeddedAttribute = 3800;
  CHECK(diskimage::collect(options, collection, error));
}

TEST("a large attribute that changed is not read") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/file", "data"));
  std::vector<uint8_t> value(3900, 1);

  if (!platform::writeEntryAttribute(dir + "/file", "large", value))
    SKIP("no extended attributes here");

  const diskimage::Collection collection = collectFolder(dir);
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

  diskimage::CollectOptions options;
  options.sources.push_back({dir, true, ""});
  options.metadataLimit = 1000;
  diskimage::Collection collection;
  std::string error;
  CHECK(!diskimage::collect(options, collection, error));
  CHECK_EQ(error, dir + "/file: com.apple.ResourceFork: the names and "
                        "attributes need more than 1000 bytes of memory");
}

TEST("times keep their nanoseconds up to the latest time") {
  const std::string dir = ut::tmpDir() + "/times";
  ut::removeAll(dir);
  REQUIRE(ut::makeDirs(dir));
  const char *const names[] = {"a", "b", "c", "d"};

  for (const char *name : names)
    REQUIRE(ut::writeFile(dir + "/" + name, name));

  setTime(dir + "/a", 999999999, 750000000);
  setTime(dir + "/b", 1000000000, 123456789);
  setTime(dir + "/c", 1000000001, 5);
  // Not -1: FreeBSD takes it as "keep the time".
  setTime(dir + "/d", -2, 500000000);
  platform::TreeEntry entry;
  REQUIRE(platform::getTreeEntry(dir + "/a", false, entry));

  if (entry.nanoseconds != 750000000)
    SKIP("the file system has no nanoseconds");

  diskimage::CollectOptions options;
  options.sources.push_back({dir, true, ""});
  options.latestTime = 1000000000;
  diskimage::Collection collection;
  std::string error;
  REQUIRE(diskimage::collect(options, collection, error));
  REQUIRE(collection.entries.size() == 5);
  const std::vector<image::VolumeInputEntry> &list = collection.entries;
  CHECK_EQ(list[1].modificationTime, 999999999);
  CHECK_EQ(list[1].modificationNanoseconds, 750000000u);
  CHECK_EQ(list[2].modificationTime, 1000000000);
  CHECK_EQ(list[2].modificationNanoseconds, 0u);
  CHECK_EQ(list[3].modificationTime, 1000000000);
  CHECK_EQ(list[3].modificationNanoseconds, 0u);
  CHECK_EQ(list[4].modificationTime, -2);
  CHECK_EQ(list[4].modificationNanoseconds, 500000000u);
}

TEST("the rules of the collector") {
  const std::string dir = ut::tmpDir() + "/rules";
  ut::removeAll(dir);
  REQUIRE(ut::makeDirs(dir + "/sub"));
  REQUIRE(ut::writeFile(dir + "/a", "data"));
  REQUIRE(link((dir + "/a").c_str(), (dir + "/b").c_str()) == 0);
  REQUIRE(ut::writeFile(dir + "/.DS_Store", "x"));
  REQUIRE(ut::writeFile(dir + "/sub/.DS_Store", "x"));
  REQUIRE(mkfifo((dir + "/pipe").c_str(), 0644) == 0);
  diskimage::CollectOptions options;
  options.sources.push_back({dir, true, ""});
  options.volumeName = "Name";
  options.rules.hardLinks = false;
  options.rules.skipSpecialFiles = true;
  options.rules.excluded.push_back(".DS_Store");
  diskimage::Collection collection;
  std::string error;
  REQUIRE(diskimage::collect(options, collection, error));
  std::string names;

  for (const image::VolumeInputEntry &entry : collection.entries) {
    names += entry.name + " ";
    CHECK(entry.hardLinkOf == image::NotLinked);
  }

  CHECK_EQ(names, "Name a b sub .DS_Store ");

  options.rules.skipSpecialFiles = false;
  CHECK(!diskimage::collect(options, collection, error));
  CHECK_EQ(error, dir + "/pipe: not a file, folder or symbolic link");

  // The file that the image replaces.
  REQUIRE(unlink((dir + "/b").c_str()) == 0);
  REQUIRE(unlink((dir + "/pipe").c_str()) == 0);
  platform::TreeEntry image;
  REQUIRE(platform::getTreeEntry(dir + "/a", false, image));
  options.hasImage = true;
  options.imageDevice = image.device;
  options.imageFile = image.file;
  REQUIRE(diskimage::collect(options, collection, error));
  CHECK_EQ(collection.entries.size(), 3u);
  options.rules.refuseImage = true;
  CHECK(!diskimage::collect(options, collection, error));
  CHECK_EQ(error, dir + "/a: the image is also a source");
}

TEST("the attributes of the root folder are kept on request") {
  const std::string dir = ut::tmpDir();

  if (!platform::writeEntryAttribute(dir, "root", std::vector<uint8_t>(3, 1)))
    SKIP("no extended attributes here");

  diskimage::CollectOptions options;
  options.sources.push_back({dir, true, ""});
  diskimage::Collection collection;
  std::string error;
  REQUIRE(diskimage::collect(options, collection, error));
  CHECK(collection.entries[0].attributes.empty());
  options.rules.rootAttributes = true;
  REQUIRE(diskimage::collect(options, collection, error));
  REQUIRE(collection.entries[0].attributes.size() == 1);
  CHECK_EQ(collection.entries[0].attributes[0].name, "root");
}

TEST("the root has the time of its folder only with its attributes") {
  const std::string dir = ut::tmpDir();
  setTime(dir, 1000000000, 5);

  diskimage::CollectOptions options;
  options.sources.push_back({dir, true, ""});
  diskimage::Collection collection;
  std::string error;
  REQUIRE(diskimage::collect(options, collection, error));
  CHECK_EQ(collection.entries[0].modificationTime, 0);
  options.rules.rootAttributes = true;
  options.latestTime = 900000000;
  REQUIRE(diskimage::collect(options, collection, error));
  CHECK_EQ(collection.entries[0].modificationTime, 900000000);
  CHECK_EQ(collection.entries[0].modificationNanoseconds, 0u);
}
