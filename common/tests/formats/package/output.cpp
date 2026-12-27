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


#include "common/formats/package/output.h"

#include <csignal>

#include <sys/wait.h>
#include <unistd.h>

#include "common/base/util/bytes.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::vector<std::string> filesIn(const std::string &directory) {
  std::vector<platform::DirectoryEntry> entries;
  REQUIRE(platform::listDirectory(directory, entries));
  std::vector<std::string> names;

  for (const platform::DirectoryEntry &entry : entries)
    names.push_back(entry.name);

  return names;
}

std::string makeFolder(const std::string &name) {
  const std::string folder = ut::tmpDir() + "/" + name;
  ut::removeAll(folder);
  REQUIRE(ut::makeDirs(folder));
  return folder;
}

} // unnamed namespace

TEST("a staged file keeps its bytes and SHA-1 and is deleted") {
  const std::string folder = makeFolder("staged");
  const platform::SignalBlock block;
  std::string path;
  {
    package::StagedFile staged(block);
    std::string error;
    REQUIRE(staged.create(folder, error));
    path = staged.getPath();
    CHECK(staged.write(reinterpret_cast<const uint8_t *>("ab"), 2));
    CHECK(staged.write(reinterpret_cast<const uint8_t *>("c"), 1));
    REQUIRE(staged.finish(error));
    CHECK_EQ(staged.size(), 3u);
    // SHA-1 of "abc", FIPS 180-2.
    CHECK_EQ(staged.sha1(), "a9993e364706816aba3e25717850c26c9cd0d89d");
    compress::MemorySink copy;
    REQUIRE(staged.copyTo(copy, error));
    CHECK_EQ(util::toString(copy.bytes), "abc");
  }
  CHECK(!ut::pathExists(path));
  CHECK(filesIn(folder).empty());
}

TEST("a staged file that was changed is not copied") {
  const std::string folder = makeFolder("staged-changed");
  const platform::SignalBlock block;
  package::StagedFile staged(block);
  std::string error;
  REQUIRE(staged.create(folder, error));
  CHECK(staged.write(reinterpret_cast<const uint8_t *>("abc"), 3));
  REQUIRE(staged.finish(error));
  REQUIRE(ut::writeFile(staged.getPath(), "abd"));
  compress::MemorySink copy;
  CHECK(!staged.copyTo(copy, error));
  CHECK_CONTAINS(error, "changed while it was written");
}

TEST("a staged file needs a folder that it can write") {
  const platform::SignalBlock block;
  package::StagedFile staged(block);
  std::string error;
  CHECK(!staged.create(ut::tmpDir() + "/missing", error));
  CHECK_CONTAINS(error, "cannot create a temporary file in ");
}

TEST("a package output replaces a file only when committed") {
  const std::string folder = makeFolder("output");
  const std::string path = folder + "/out.pkg";
  REQUIRE(ut::writeFile(path, "old"));
  {
    package::PackageOutput output(path, {});
    CHECK(output.write(reinterpret_cast<const uint8_t *>("new"), 3));
  }
  std::string content;
  REQUIRE(ut::readFile(path, content));
  CHECK_EQ(content, "old");
  CHECK_EQ(filesIn(folder).size(), 1u);
  package::PackageOutput output(path, {});
  std::string error;
  CHECK(output.write(reinterpret_cast<const uint8_t *>("new"), 3));
  REQUIRE(output.commit(error));
  REQUIRE(ut::readFile(path, content));
  CHECK_EQ(content, "new");
}

TEST("a package output refuses an input as destination") {
  const std::string folder = makeFolder("output-alias");
  const std::string path = folder + "/in.pkg";
  REQUIRE(ut::writeFile(path, "input"));
  platform::FileInfo info;
  REQUIRE(platform::getFileInfo(path, true, info));
  package::PackageOutput output(path, {{info.device, info.file}});
  CHECK(!output.write(reinterpret_cast<const uint8_t *>("x"), 1));
  CHECK(!output.getError().empty());
}

TEST("a staged file stops when a signal is pending") {
  const std::string folder = makeFolder("staged-signal");
  const pid_t child = fork();
  REQUIRE(child >= 0);

  if (!child) {
    {
      const platform::SignalBlock block;
      package::StagedFile staged(block);
      std::string error;
      const uint8_t byte = 0;

      if (!staged.create(folder, error) || !staged.write(&byte, 1) ||
          raise(SIGTERM) || staged.write(&byte, 1))
        _exit(1);
    }

    _exit(1);
  }

  int status = 0;
  REQUIRE(waitpid(child, &status, 0) == child);
  CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM);
  CHECK(filesIn(folder).empty());
}
