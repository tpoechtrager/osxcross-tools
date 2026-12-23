/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

// Changes: all files are replaced, or none, whatever stops it.

#include "bundle/changes.h"

#include <csignal>

#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "common/base/util/file.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace {

// Two files that are replaced, one that is deleted and one in a new directory.
struct Tree {
  Tree() : dir(ut::tmpDir() + "/tree") {
    ut::removeAll(dir);
    REQUIRE(ut::makeDirs(dir));
    REQUIRE(ut::writeFile(dir + "/a", "old a", 0755));
    REQUIRE(ut::writeFile(dir + "/b", "old b", 0640));
    REQUIRE(ut::writeFile(dir + "/gone", "old gone"));
    changes.write(dir + "/a", util::toBytes(std::string("new a")));
    changes.remove(dir + "/gone");
    changes.write(dir + "/b", util::toBytes(std::string("new b")));
    changes.write(dir + "/sub/c", util::toBytes(std::string("new c")));
  }

  // All names with their content and mode.
  std::string list() const {
    std::string text;
    std::vector<std::string> names;
    REQUIRE(util::listDirectory(dir, names));

    for (std::string name : names) {
      struct stat st;

      if (name == "sub") {
        std::vector<std::string> inner;
        REQUIRE(util::listDirectory(dir + "/sub", inner));
        CHECK_EQ(inner.size(), 1u);
        name += "/c";
      }

      std::string data;
      REQUIRE(!stat((dir + "/" + name).c_str(), &st));
      REQUIRE(ut::readFile(dir + "/" + name, data));
      text += name + "=" + data + "," +
              (st.st_mode & 0100 ? "x" : st.st_mode & 0040 ? "g" : "-") + ";";
    }

    return text;
  }

  // The new file in the temporary directory next to 'path'.
  std::string getStaged(const std::string &path) const {
    std::vector<std::string> names;
    std::string error;
    REQUIRE(util::listDirectory(util::getDirName(path), names));

    for (const std::string &name : names) {
      const std::string staged =
          util::getDirName(path) + "/" + name + "/new";
      std::string data, wanted;

      if (bundle::Changes::isTemporary(name, error) &&
          ut::readFile(staged, data) &&
          data == "new " + util::getBaseName(path))
        return staged;
    }

    return std::string();
  }

  std::string dir;
  bundle::Changes changes;
};

const char *const Old = "a=old a,x;b=old b,g;gone=old gone,g;";
const char *const New = "a=new a,x;b=new b,g;sub/c=new c,g;";
const int FileCount = 4;

} // unnamed namespace

TEST("changes are made completely") {
  umask(022);
  Tree tree;
  std::string error;
  int steps = 0;
  CHECK_EQ(tree.list(), Old);
  tree.changes.onStep = [&](const std::string &) {
    ++steps;
    // The names that stay are there all the time.
    CHECK(util::isRegularFile(tree.dir + "/a"));
    CHECK(util::isRegularFile(tree.dir + "/b"));
    return true;
  };
  CHECK(tree.changes.apply(error));
  CHECK_EQ(error, "");
  CHECK_EQ(steps, 2 * FileCount);
  CHECK_EQ(tree.list(), New);
}

TEST("changes are taken back after an error in any step") {
  umask(022);

  for (int last = 0; last < 2 * FileCount; ++last) {
    ut::Context context(std::to_string(last));
    Tree tree;
    std::string error;
    int step = 0;
    tree.changes.onStep = [&](const std::string &) { return step++ < last; };
    CHECK(!tree.changes.apply(error));
    CHECK_CONTAINS(error, ": stopped");
    CHECK_EQ(tree.list(), Old);
  }
}

TEST("changes are taken back when a file cannot be renamed") {
  umask(022);

  for (const char *name : {"/a", "/b", "/sub/c"}) {
    ut::Context context(name);
    Tree tree;
    std::string error;
    int step = 0;
    tree.changes.onStep = [&](const std::string &path) {
      if (++step > FileCount && path == tree.dir + name) {
        const std::string staged = tree.getStaged(path);
        CHECK(!staged.empty());
        CHECK(!unlink(staged.c_str()));
      }

      return true;
    };
    CHECK(!tree.changes.apply(error));
    CHECK_EQ(error, tree.dir + name + ": No such file or directory");
    CHECK_EQ(tree.list(), Old);
  }
}

TEST("a signal does not leave half of the changes") {
  umask(022);

  for (int last = 1; last <= 2 * FileCount; ++last) {
    ut::Context context(std::to_string(last));
    Tree tree;
    const pid_t child = fork();
    REQUIRE(child >= 0);

    if (!child) {
      std::string error;
      int step = 0;
      tree.changes.onStep = [&](const std::string &) {
        if (++step == last)
          raise(last % 2 ? SIGINT : SIGTERM);

        return true;
      };
      tree.changes.apply(error);
      _exit(1);
    }

    int status = 0;
    REQUIRE(waitpid(child, &status, 0) == child);
    CHECK(WIFSIGNALED(status) &&
          WTERMSIG(status) == (last % 2 ? SIGINT : SIGTERM));
    // Once all new files are written, the rest takes no time.
    CHECK_EQ(tree.list(), last <= FileCount ? Old : New);
  }
}

TEST("the names of temporary directories") {
  std::string error;
  const std::string name = ".codesign-0123456789abcdef01234567";
  CHECK(bundle::Changes::isTemporary(name, error));
  CHECK_CONTAINS(error, name + ": left by a codesign that was killed");
  CHECK(bundle::Changes::isTemporary("/x/" + name + "/old", error));
  CHECK_CONTAINS(error, "/x/" + name + ": left");
  CHECK(!bundle::Changes::isTemporary("/x/" + name + "0/old", error));
  CHECK(!bundle::Changes::isTemporary("/x/.codesign-notes", error));
  CHECK(!bundle::Changes::isTemporary("", error));
}
