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

// walkTree() of base/platform/tree.h.

#include <cerrno>
#include <string>
#include <vector>

#include "common/base/platform/directory.h"
#include "common/base/platform/platform.h"
#include "common/base/platform/tree.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

#ifndef _WIN32
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace {

class Collector : public platform::TreeVisitor {
public:
  Collector() : skipDirectory(), stopAt() {}

  Action entry(const platform::TreeEntry &e) override {
    entries.push_back(e);

    if (e.path == stopAt)
      return STOP;

    return e.path == skipDirectory ? SKIP : CONTINUE;
  }

  std::vector<platform::TreeEntry> entries;
  std::string skipDirectory;
  std::string stopAt;

  std::vector<std::string> paths() const {
    std::vector<std::string> list;

    for (const platform::TreeEntry &e : entries)
      list.push_back(e.path);

    return list;
  }
};

typedef std::vector<std::string> Strings;

} // unnamed namespace

#ifdef _WIN32

TEST("walkTree says that Windows does not support it") {
  Collector collector;
  std::string error;
  CHECK(!platform::walkTree(ut::tmpDir(), collector, error));
  CHECK_CONTAINS(error, "not supported on Windows");
  CHECK(collector.entries.empty());
}

#else

namespace {

// root/
//   b/            (0750)
//     inner.txt   "inner!"  (0640, time 1000000000)
//   a.txt         "abc"     (0644)
//   empty/
//   link -> b/inner.txt
std::string makeTree(const std::string &name) {
  const std::string root = ut::tmpDir() + "/" + name;
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root));
  // New files get the group of their directory on BSD and macOS, and /tmp may
  // belong to another group than the user.
  REQUIRE(!chown(root.c_str(), static_cast<uid_t>(-1), getgid()));
  REQUIRE(ut::makeDirs(root + "/b"));
  REQUIRE(ut::makeDirs(root + "/empty"));
  REQUIRE(ut::writeFile(root + "/a.txt", "abc"));
  REQUIRE(ut::writeFile(root + "/b/inner.txt", "inner!"));
  REQUIRE(ut::makeSymlink("b/inner.txt", root + "/link"));
  REQUIRE(!chmod((root + "/b").c_str(), 0750));
  REQUIRE(!chmod((root + "/b/inner.txt").c_str(), 0640));
  struct timeval times[2];
  times[0].tv_sec = times[1].tv_sec = 1000000000;
  times[0].tv_usec = times[1].tv_usec = 0;
  REQUIRE(!utimes((root + "/b/inner.txt").c_str(), times));
  return root;
}

} // unnamed namespace

TEST("walkTree lists a tree in order with its metadata") {
  const std::string root = makeTree("walk-tree");
  Collector collector;
  std::string error;
  REQUIRE(platform::walkTree(root, collector, error));
  CHECK_EQ(error, "");
  CHECK(collector.paths() == (Strings{"a.txt", "b", "b/inner.txt", "empty",
                                      "link"}));
  const std::vector<platform::TreeEntry> &list = collector.entries;
  CHECK_EQ(list[0].type, platform::FILE_REGULAR);
  CHECK_EQ(list[0].size, 3u);
  CHECK_EQ(list[1].type, platform::FILE_DIRECTORY);
  CHECK_EQ(list[1].mode, 0750u);
  CHECK_EQ(list[1].size, 0u);
  CHECK_EQ(list[2].type, platform::FILE_REGULAR);
  CHECK_EQ(list[2].size, 6u);
  CHECK_EQ(list[2].mode, 0640u);
  CHECK_EQ(list[2].modificationTime, 1000000000);
  CHECK_EQ(list[3].type, platform::FILE_DIRECTORY);
  CHECK_EQ(list[4].type, platform::FILE_SYMLINK);
  CHECK_EQ(list[4].link, "b/inner.txt");
  CHECK_EQ(list[4].size, 0u);

  // The owner is the user that made the files.
  for (const platform::TreeEntry &e : list) {
    CHECK_EQ(e.uid, static_cast<uint32_t>(getuid()));
    CHECK_EQ(e.gid, static_cast<uint32_t>(getgid()));
  }
}

TEST("walkTree does not enter a skipped directory and stops on request") {
  const std::string root = makeTree("walk-tree-control");
  std::string error;
  Collector skipping;
  skipping.skipDirectory = "b";
  REQUIRE(platform::walkTree(root, skipping, error));
  CHECK(skipping.paths() == (Strings{"a.txt", "b", "empty", "link"}));

  Collector stopping;
  stopping.stopAt = "b/inner.txt";
  REQUIRE(platform::walkTree(root, stopping, error));
  CHECK(stopping.paths() == (Strings{"a.txt", "b", "b/inner.txt"}));

  // A stop inside a directory ends the walk of its parents as well.
  Collector first;
  first.stopAt = "a.txt";
  REQUIRE(platform::walkTree(root, first, error));
  CHECK(first.paths() == Strings{"a.txt"});
}

TEST("walkTree follows a link at the root only") {
  const std::string root = makeTree("walk-tree-link");
  const std::string alias = ut::tmpDir() + "/walk-tree-alias";
  ut::removeAll(alias);
  REQUIRE(ut::makeSymlink(root, alias));
  Collector collector;
  std::string error;
  REQUIRE(platform::walkTree(alias, collector, error));
  CHECK_EQ(collector.paths().size(), 5u);
  CHECK_EQ(collector.entries[4].type, platform::FILE_SYMLINK);
}

TEST("walkTree reports a root that is not a directory") {
  const std::string root = makeTree("walk-tree-errors");
  Collector collector;
  std::string error;
  CHECK(!platform::walkTree(root + "/a.txt", collector, error));
  CHECK_CONTAINS(error, root + "/a.txt: ");
  CHECK(!platform::walkTree(root + "/missing", collector, error));
  CHECK_CONTAINS(error, root + "/missing: ");
  CHECK(collector.entries.empty());
}

TEST("walkTree reports a directory that cannot be read") {
  if (geteuid() == 0)
    return; // root reads it anyway

  const std::string root = makeTree("walk-tree-denied");
  REQUIRE(!chmod((root + "/b").c_str(), 0));
  Collector collector;
  std::string error;
  const bool walked = platform::walkTree(root, collector, error);
  REQUIRE(!chmod((root + "/b").c_str(), 0750));
  CHECK(!walked);
  CHECK_CONTAINS(error, root + "/b: ");
}

TEST("walkTree gives the open directory and tells when it leaves one") {
  const std::string root = makeTree("walk-tree-leave");

  struct Recorder : Collector {
    Strings events;

    platform::TreeVisitor::Action
    entry(const platform::TreeEntry &e) override {
      events.push_back("+" + e.path);
      REQUIRE(e.directory != nullptr);
      platform::FileInfo info;
      CHECK(e.directory->getInfo(e.name, info));
      CHECK_EQ(info.file, e.file);
      return Collector::entry(e);
    }

    void leave(const platform::TreeEntry &e) override {
      events.push_back("-" + e.path);
    }
  } recorder;

  std::string error;
  REQUIRE(platform::walkTree(root, recorder, error));
  CHECK(recorder.events == (Strings{"+a.txt", "+b", "+b/inner.txt", "-b",
                                    "+empty", "-empty", "+link"}));

  Recorder skipping;
  skipping.skipDirectory = "b";
  REQUIRE(platform::walkTree(root, skipping, error));
  CHECK(skipping.events ==
        (Strings{"+a.txt", "+b", "+empty", "-empty", "+link"}));
}

TEST("walkTree goes on past an error when the visitor says so") {
  if (geteuid() == 0)
    return; // root reads it anyway

  const std::string root = makeTree("walk-tree-failed");
  REQUIRE(!chmod((root + "/b").c_str(), 0));

  struct Tolerant : Collector {
    Strings failures;
    Strings left;

    bool failed(const std::string &path, int errorNumber) override {
      failures.push_back(path);
      CHECK_EQ(errorNumber, EACCES);
      return true;
    }

    void leave(const platform::TreeEntry &e) override {
      left.push_back(e.path);
    }
  } visitor;

  std::string error;
  const bool walked = platform::walkTree(root, visitor, error);
  REQUIRE(!chmod((root + "/b").c_str(), 0750));
  CHECK(walked);
  CHECK(visitor.failures == Strings{root + "/b"});
  CHECK(visitor.left == (Strings{"b", "empty"}));
  CHECK(visitor.paths() == (Strings{"a.txt", "b", "empty", "link"}));
}

TEST("walkTree tells the identity, the links, the kind and the root") {
  const std::string root = makeTree("walk-tree-identity");
  REQUIRE(!link((root + "/a.txt").c_str(), (root + "/b/again").c_str()));
  REQUIRE(!mkfifo((root + "/fifo").c_str(), 0600));
  struct RootCollector : Collector {
    bool root(const platform::TreeEntry &entry) override {
      roots.push_back(entry);
      return true;
    }
    std::vector<platform::TreeEntry> roots;
  } collector;
  std::string error;
  REQUIRE(platform::walkTree(root, collector, error));
  REQUIRE(collector.roots.size() == 1);
  CHECK_EQ(collector.roots[0].path, "");
  CHECK_EQ(collector.roots[0].type, platform::FILE_DIRECTORY);
  struct stat st;
  REQUIRE(!lstat((root + "/a.txt").c_str(), &st));
  const std::vector<platform::TreeEntry> &list = collector.entries;
  REQUIRE(list.size() == 7);
  CHECK_EQ(list[0].path, "a.txt");
  CHECK_EQ(list[0].linkCount, 2u);
  CHECK_EQ(list[0].file, static_cast<uint64_t>(st.st_ino));
  CHECK_EQ(list[0].device, static_cast<uint64_t>(st.st_dev));
  CHECK_EQ(list[2].path, "b/again");
  CHECK_EQ(list[2].file, list[0].file);
  CHECK_EQ(list[2].linkCount, 2u);
  CHECK_EQ(list[3].special, platform::NOT_SPECIAL);
  CHECK_EQ(list[5].path, "fifo");
  CHECK_EQ(list[5].type, platform::FILE_OTHER);
  CHECK_EQ(list[5].special, platform::SPECIAL_FIFO);
}

TEST("walkTree stops when the root is refused") {
  const std::string root = makeTree("walk-tree-refused");
  struct Refusing : Collector {
    bool root(const platform::TreeEntry &) override { return false; }
  } collector;
  std::string error;
  REQUIRE(platform::walkTree(root, collector, error));
  CHECK(collector.entries.empty());
}

TEST("walkTree stops at a directory that was replaced after it was listed") {
  const std::string root = makeTree("walk-tree-replaced");

  struct Replacing : Collector {
    std::string root;

    platform::TreeVisitor::Action
    entry(const platform::TreeEntry &item) override {
      if (item.path == "b") {
        REQUIRE(!rename((root + "/b").c_str(), (root + "/was-b").c_str()));
        REQUIRE(ut::makeDirs(root + "/b"));
      }

      return Collector::entry(item);
    }
  } collector;

  collector.root = root;
  std::string error;
  CHECK(!platform::walkTree(root, collector, error));
  CHECK_CONTAINS(error, "/b: ");
}

TEST("openFileBelow does not wait for the writer of a FIFO") {
  const std::string root = makeTree("open-below-fifo");
  REQUIRE(!mkfifo((root + "/fifo").c_str(), 0644));
  platform::FileReader reader;
  CHECK(!platform::openFileBelow(root, "fifo", reader));
}

TEST("an open file is described whatever its name leads to by now") {
  const std::string root = makeTree("open-info");
  platform::FileReader reader;
  REQUIRE(reader.open(root + "/a.txt"));
  platform::FileInfo before, after;
  REQUIRE(reader.getInfo(before));
  CHECK_EQ(before.type, platform::FILE_REGULAR);
  CHECK_EQ(before.size, 3u);
  REQUIRE(!rename((root + "/b/inner.txt").c_str(),
                  (root + "/a.txt").c_str()));
  REQUIRE(reader.getInfo(after));
  CHECK_EQ(after.file, before.file);
  CHECK_EQ(after.size, 3u);
}

TEST("openFileBelow reads a file through directories and follows no link") {
  const std::string root = makeTree("open-below");
  REQUIRE(ut::makeSymlink("b", root + "/alias"));
  platform::FileReader reader;
  REQUIRE(platform::openFileBelow(root, "b/inner.txt", reader));
  CHECK_EQ(reader.getSize(), 6u);
  REQUIRE(platform::openFileBelow(root, "a.txt", reader));
  CHECK_EQ(reader.getSize(), 3u);
  CHECK(!platform::openFileBelow(root, "alias/inner.txt", reader));
  CHECK(!platform::openFileBelow(root, "link", reader));
  CHECK(!platform::openFileBelow(root, "b/missing", reader));
}

TEST("getTreeEntry and getInfo describe a link, its target and an open file") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/file", "12345"));
  REQUIRE(ut::makeSymlink("file", dir + "/link"));

  platform::TreeEntry entry;
  REQUIRE(platform::getTreeEntry(dir + "/link", false, entry));
  CHECK_EQ(entry.type, platform::FILE_SYMLINK);
  CHECK_EQ(entry.link, "file");
  REQUIRE(platform::getTreeEntry(dir + "/link", true, entry));
  CHECK_EQ(entry.type, platform::FILE_REGULAR);
  CHECK_EQ(entry.size, 5u);
  CHECK_EQ(entry.uid, static_cast<uint32_t>(getuid()));
  CHECK(!platform::getTreeEntry(dir + "/none", true, entry));

  platform::FileReader reader;
  platform::FileInfo info;
  CHECK(!reader.getInfo(info));
  REQUIRE(reader.open(dir + "/link"));
  REQUIRE(reader.getInfo(info));
  CHECK_EQ(info.type, platform::FILE_REGULAR);
  CHECK_EQ(info.size, 5u);
  CHECK_EQ(info.file, entry.file);
  CHECK_EQ(info.modificationTime,
           entry.modificationTime * 1000000000 + entry.nanoseconds);
}

TEST("isMacOS tells the system that the program runs on") {
#ifdef __APPLE__
  CHECK(platform::isMacOS());
#else
  CHECK(!platform::isMacOS());
#endif
}

#endif
