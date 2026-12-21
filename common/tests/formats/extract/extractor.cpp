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

#include "common/formats/extract/extractor.h"

#include <sys/stat.h>
#include <unistd.h>

#include "test-framework/files.h"
#include "test-framework/test.h"

#ifndef _WIN32

namespace {

unpack::Entry makeEntry(const std::string &path, unpack::Entry::Type type,
                        uint32_t mode, uint64_t size = 0) {
  unpack::Entry entry;
  entry.path = path;
  entry.type = type;
  entry.hasMode = true;
  entry.mode = mode;
  entry.size = size;
  return entry;
}

// Writes one entry as a format would: scan, then create it.
bool put(unpack::Extractor &extractor, const unpack::Entry &entry,
         const std::string &data, std::string &error) {
  bool selected = false;

  if (!extractor.scan(entry, selected, error))
    return false;

  if (!selected)
    return true;

  switch (entry.type) {
  case unpack::Entry::DIRECTORY:
    return extractor.makeDirectory(entry, error);
  case unpack::Entry::SYMLINK:
    return extractor.makeSymlink(entry, error);
  case unpack::Entry::FILE:
    return extractor.beginFile(entry, true, std::vector<unpack::Entry>(),
                               error) &&
           extractor.write(reinterpret_cast<const uint8_t *>(data.data()),
                           data.size(), error) &&
           extractor.endFile(error);
  default:
    return false;
  }
}

std::string contentOf(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

unsigned modeOf(const std::string &path) {
  struct stat info;
  REQUIRE(lstat(path.c_str(), &info) == 0);
  return info.st_mode & 07777;
}

// A fresh directory with an open root.
struct Target {
  explicit Target(const std::string &name)
      : path(ut::tmpDir() + "/" + name) {
    ut::removeAll(path);
    REQUIRE(ut::makeDirs(path));
    REQUIRE(root.openRoot(path));
  }

  std::string path;
  platform::Directory root;
};

} // unnamed namespace

TEST("a tree is written with its modes and links") {
  Target target("extract-tree");
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));
  REQUIRE(put(extractor, makeEntry("d", unpack::Entry::DIRECTORY, 0750), "",
              error));
  REQUIRE(put(extractor, makeEntry("d/f", unpack::Entry::FILE, 0644, 3),
              "abc", error));
  // The directory of a file without an entry of its own is created.
  REQUIRE(put(extractor, makeEntry("x/y/g", unpack::Entry::FILE, 04755, 1),
              "g", error));
  unpack::Entry link = makeEntry("d/l", unpack::Entry::SYMLINK, 0777);
  link.link = "f";
  REQUIRE(put(extractor, link, "", error));
  REQUIRE(extractor.finish(error));

  CHECK_EQ(contentOf(target.path + "/d/f"), "abc");
  CHECK_EQ(modeOf(target.path + "/d"), 0750u & ~platform::getUmask());
  CHECK_EQ(modeOf(target.path + "/d/f"), 0644u & ~platform::getUmask());
  // setuid is never set.
  CHECK_EQ(modeOf(target.path + "/x/y/g"), 0755u & ~platform::getUmask());
  CHECK_EQ(modeOf(target.path + "/x"), 0700u);
  char buffer[16];
  const ssize_t n =
      readlink((target.path + "/d/l").c_str(), buffer, sizeof(buffer));
  REQUIRE(n == 1);
  CHECK_EQ(std::string(buffer, 1), "f");
  CHECK(!extractor.strippedNote().empty());
}

TEST("hostile names and repeated names are errors") {
  Target target("extract-hostile");
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  std::string error;
  REQUIRE(extractor.rootReady(error));

  for (const char *name : {"../outside", "/abs", "a/../../b", "a//b"}) {
    ut::Context context(name);
    CHECK(!put(extractor, makeEntry(name, unpack::Entry::FILE, 0644, 1), "x",
               error));
  }

  CHECK(!ut::pathExists(target.path + "/../outside"));
  REQUIRE(put(extractor, makeEntry("f", unpack::Entry::FILE, 0644, 1), "x",
              error));
  CHECK(!put(extractor, makeEntry("f", unpack::Entry::FILE, 0644, 1), "y",
             error));
  CHECK(!put(extractor, makeEntry("f/g", unpack::Entry::FILE, 0644, 1), "y",
             error));
  CHECK_EQ(contentOf(target.path + "/f"), "x");
}

TEST("existing entries are kept unless replacement was asked for") {
  Target target("extract-existing");
  REQUIRE(ut::writeFile(target.path + "/f", "old"));
  REQUIRE(ut::makeDirs(target.path + "/dir"));
  const std::string outside = ut::tmpDir() + "/extract-outside";
  ut::removeAll(outside);
  REQUIRE(ut::makeDirs(outside));
  REQUIRE(ut::makeSymlink(outside, target.path + "/link"));
  std::string error;

  {
    unpack::Extractor extractor(target.root, unpack::Limits(),
                                std::vector<std::string>());
    REQUIRE(extractor.rootReady(error));
    const unpack::Entry entry = makeEntry("f", unpack::Entry::FILE, 0644, 3);
    CHECK(!extractor.checkDestination(entry, error));
    CHECK(!put(extractor, entry, "new", error));
    CHECK_EQ(contentOf(target.path + "/f"), "old");
    // A symbolic link in the path is never followed.
    CHECK(!put(extractor, makeEntry("link/x", unpack::Entry::FILE, 0644, 1),
               "x", error));
    CHECK(!ut::pathExists(outside + "/x"));
    // A directory that exists is entered and not changed.
    chmod((target.path + "/dir").c_str(), 0711);
    REQUIRE(put(extractor, makeEntry("dir", unpack::Entry::DIRECTORY, 0700),
                "", error));
    REQUIRE(put(extractor, makeEntry("dir/n", unpack::Entry::FILE, 0644, 1),
                "n", error));
    REQUIRE(extractor.finish(error));
    CHECK_EQ(modeOf(target.path + "/dir"), 0711u);
  }

  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  extractor.setReplace(true);
  REQUIRE(extractor.rootReady(error));
  REQUIRE(put(extractor, makeEntry("f", unpack::Entry::FILE, 0644, 3), "new",
              error));
  CHECK_EQ(contentOf(target.path + "/f"), "new");
}

TEST("the input file is never replaced") {
  Target target("extract-input");
  REQUIRE(ut::writeFile(target.path + "/in", "input"));
  struct stat info;
  REQUIRE(stat((target.path + "/in").c_str(), &info) == 0);
  unpack::Extractor extractor(target.root, unpack::Limits(),
                              std::vector<std::string>());
  extractor.setReplace(true);
  extractor.setInput(std::vector<unpack::FileKey>(
      1, unpack::FileKey(static_cast<uint64_t>(info.st_dev),
                         static_cast<uint64_t>(info.st_ino))));
  std::string error;
  REQUIRE(extractor.rootReady(error));
  CHECK(!put(extractor, makeEntry("in", unpack::Entry::FILE, 0644, 1), "x",
             error));
  CHECK_EQ(contentOf(target.path + "/in"), "input");
}

TEST("the limits and the selection") {
  Target target("extract-limits");
  std::string error;
  unpack::Limits limits;
  limits.maxEntries = 2;
  limits.maxBytes = 4;
  limits.maxDepth = 2;
  {
    unpack::Extractor extractor(target.root, limits,
                                std::vector<std::string>());
    REQUIRE(extractor.rootReady(error));
    REQUIRE(put(extractor, makeEntry("a", unpack::Entry::FILE, 0644, 3), "abc",
                error));
    CHECK(!put(extractor, makeEntry("b", unpack::Entry::FILE, 0644, 3), "abc",
               error));
    CHECK(!put(extractor, makeEntry("c", unpack::Entry::FILE, 0644, 1), "x",
               error));
    CHECK(!put(extractor, makeEntry("p/q/r", unpack::Entry::FILE, 0644, 1),
               "x", error));
  }

  Target selected("extract-selection");
  unpack::Extractor extractor(selected.root, unpack::Limits(),
                              std::vector<std::string>(1, "keep"));
  REQUIRE(extractor.rootReady(error));
  REQUIRE(put(extractor, makeEntry("keep/a", unpack::Entry::FILE, 0644, 1),
              "a", error));
  REQUIRE(put(extractor, makeEntry("other", unpack::Entry::FILE, 0644, 1),
              "o", error));
  REQUIRE(extractor.finish(error));
  CHECK(ut::pathExists(selected.path + "/keep/a"));
  CHECK(!ut::pathExists(selected.path + "/other"));

  Target missing("extract-missing");
  unpack::Extractor wanted(missing.root, unpack::Limits(),
                           std::vector<std::string>(1, "none"));
  REQUIRE(wanted.rootReady(error));
  REQUIRE(put(wanted, makeEntry("a", unpack::Entry::FILE, 0644, 1), "a",
              error));
  CHECK(!wanted.checkSelection(error));
}

#endif
