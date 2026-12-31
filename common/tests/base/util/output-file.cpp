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

#include "common/base/util/output-file.h"

#include <sys/stat.h>
#include <unistd.h>

#include "test-framework/files.h"
#include "test-framework/test.h"

#ifndef _WIN32

#include <atomic>
#include <csignal>
#include <thread>

namespace {

const std::vector<std::pair<uint64_t, uint64_t> > NoInputs;

std::string dirOf(const std::string &name) {
  const std::string dir = ut::tmpDir() + "/" + name;
  ut::removeAll(dir);
  REQUIRE(ut::makeDirs(dir));
  return dir;
}

std::string contentOf(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

std::vector<std::string> namesIn(const std::string &dir) {
  std::vector<platform::DirectoryEntry> entries;
  REQUIRE(platform::listDirectory(dir, entries));
  std::vector<std::string> names;

  for (const platform::DirectoryEntry &entry : entries)
    names.push_back(entry.name);

  return names;
}

bool put(util::OutputFile &file, const std::string &text) {
  return file.write(reinterpret_cast<const uint8_t *>(text.data()),
                    text.size());
}

} // unnamed namespace

TEST("the destination appears when the file is committed") {
  const std::string dir = dirOf("output-commit");
  util::OutputFile file;
  std::string error;
  REQUIRE(file.open(dir + "/out.pkg", false, NoInputs, error));
  CHECK(put(file, "some "));
  CHECK(put(file, "data"));
  // Until the commit there is a temporary file and no destination.
  CHECK(!ut::pathExists(dir + "/out.pkg"));
  CHECK_EQ(namesIn(dir).size(), 1u);
  CHECK_EQ(contentOf(file.getTemporaryPath()), "some data");
  REQUIRE(file.commit(error));
  CHECK_EQ(contentOf(dir + "/out.pkg"), "some data");
  CHECK_EQ(namesIn(dir), std::vector<std::string>(1, "out.pkg"));
}

TEST("an abandoned or destroyed file leaves the destination and no trace") {
  const std::string dir = dirOf("output-abandon");
  REQUIRE(ut::writeFile(dir + "/out", "old"));
  std::string error;

  {
    util::OutputFile file;
    REQUIRE(file.open(dir + "/out", true, NoInputs, error));
    CHECK(put(file, "new"));
  }

  CHECK_EQ(contentOf(dir + "/out"), "old");
  CHECK_EQ(namesIn(dir), std::vector<std::string>(1, "out"));

  util::OutputFile file;
  REQUIRE(file.open(dir + "/other", false, NoInputs, error));
  file.abandon();
  CHECK_EQ(namesIn(dir), std::vector<std::string>(1, "out"));
  CHECK(!file.commit(error));
}

TEST("an existing destination needs overwrite and keeps its link") {
  const std::string dir = dirOf("output-existing");
  REQUIRE(ut::writeFile(dir + "/out", "old"));
  REQUIRE(ut::writeFile(dir + "/target", "target"));
  REQUIRE(ut::makeSymlink("target", dir + "/link"));
  std::string error;
  util::OutputFile file;

  CHECK(!file.open(dir + "/out", false, NoInputs, error));
  CHECK_CONTAINS(error, "exists");
  CHECK(!file.open(dir + "/link", false, NoInputs, error));
  CHECK(!file.open(dir, true, NoInputs, error));
  CHECK_CONTAINS(error, "is a directory");

  REQUIRE(file.open(dir + "/out", true, NoInputs, error));
  CHECK(put(file, "new"));
  REQUIRE(file.commit(error));
  CHECK_EQ(contentOf(dir + "/out"), "new");

  // A symbolic link is replaced, its target is not written.
  util::OutputFile second;
  REQUIRE(second.open(dir + "/link", true, NoInputs, error));
  CHECK(put(second, "through"));
  REQUIRE(second.commit(error));
  CHECK_EQ(contentOf(dir + "/target"), "target");
  CHECK_EQ(contentOf(dir + "/link"), "through");
  struct stat info;
  REQUIRE(lstat((dir + "/link").c_str(), &info) == 0);
  CHECK(S_ISREG(info.st_mode));
}

TEST("the input is never the destination, also through links") {
  const std::string dir = dirOf("output-alias");
  REQUIRE(ut::writeFile(dir + "/in", "input"));
  REQUIRE(ut::makeSymlink("in", dir + "/symlink"));
  REQUIRE(link((dir + "/in").c_str(), (dir + "/hardlink").c_str()) == 0);
  struct stat info;
  REQUIRE(stat((dir + "/in").c_str(), &info) == 0);
  const std::vector<std::pair<uint64_t, uint64_t> > inputs(
      1, std::make_pair(static_cast<uint64_t>(info.st_dev),
                        static_cast<uint64_t>(info.st_ino)));
  std::string error;

  for (const char *name : {"in", "symlink", "hardlink"}) {
    ut::Context context(name);
    util::OutputFile file;
    CHECK(!file.open(dir + "/" + name, true, inputs, error));
    CHECK_CONTAINS(error, "is the input");
  }

  CHECK_EQ(contentOf(dir + "/in"), "input");
  CHECK_EQ(namesIn(dir).size(), 3u);
}

TEST("of two files for one new destination only one is committed") {
  const std::string dir = dirOf("output-race");
  const std::string out = dir + "/out";

  for (int round = 0; round < 1000; ++round) {
    util::OutputFile files[2];
    std::string errors[2];
    bool done[2] = {false, false};
    std::atomic<int> waiting(2);

    for (int i = 0; i < 2; ++i)
      REQUIRE(files[i].open(out, false, NoInputs, errors[i]));

    const auto commit = [&](int i) {
      --waiting;

      while (waiting != 0)
        std::this_thread::yield();

      done[i] = files[i].commit(errors[i]);
    };
    std::thread other(commit, 1);
    commit(0);
    other.join();
    REQUIRE(done[0] != done[1]);
    CHECK_CONTAINS(errors[done[0] ? 1 : 0], "exists");
    CHECK_EQ(namesIn(dir), std::vector<std::string>(1, "out"));
    REQUIRE(unlink(out.c_str()) == 0);
  }
}

TEST("an input that is moved to the destination is not replaced") {
  const std::string dir = dirOf("output-moved");
  REQUIRE(ut::writeFile(dir + "/in", "input"));
  REQUIRE(ut::writeFile(dir + "/out", "old"));
  struct stat info;
  REQUIRE(stat((dir + "/in").c_str(), &info) == 0);
  const std::vector<std::pair<uint64_t, uint64_t> > inputs(
      1, std::make_pair(static_cast<uint64_t>(info.st_dev),
                        static_cast<uint64_t>(info.st_ino)));
  util::OutputFile file;
  std::string error;
  REQUIRE(file.open(dir + "/out", true, inputs, error));
  CHECK(put(file, "new"));
  REQUIRE(rename((dir + "/in").c_str(), (dir + "/out").c_str()) == 0);
  CHECK(!file.commit(error));
  CHECK_CONTAINS(error, "is the input");
  CHECK_EQ(contentOf(dir + "/out"), "input");
  CHECK_EQ(namesIn(dir), std::vector<std::string>(1, "out"));
}

TEST("a destination that cannot be examined is not taken for another file") {
  const std::string dir = dirOf("output-loop");
  const std::vector<std::pair<uint64_t, uint64_t> > inputs(
      1, std::make_pair(uint64_t(0), uint64_t(0)));
  const std::string loop = dir + "/loop";
  REQUIRE(ut::makeSymlink("loop", loop));
  std::string error;
  util::OutputFile file;
  CHECK(!file.open(loop, true, inputs, error));
  CHECK_CONTAINS(error, "cannot examine");

  // Also when it appears after open().
  REQUIRE(file.open(dir + "/out", true, inputs, error));
  REQUIRE(ut::makeSymlink("out", dir + "/out"));
  CHECK(!file.commit(error));
  CHECK_CONTAINS(error, "cannot examine");
  CHECK_EQ(namesIn(dir).size(), 2u);
}

TEST("nothing is committed while a signal is held back") {
  const std::string dir = dirOf("output-signal");
  REQUIRE(ut::writeFile(dir + "/out", "old"));
  struct sigaction action = {};
  struct sigaction old;
  action.sa_handler = [](int) {};
  REQUIRE(sigaction(SIGTERM, &action, &old) == 0);
  {
    const platform::SignalBlock block;
    util::OutputFile file;
    std::string error;
    REQUIRE(file.open(dir + "/out", true, NoInputs, error));
    CHECK(put(file, "new"));
    REQUIRE(raise(SIGTERM) == 0);
    CHECK(!file.commit(error, &block));
    CHECK_EQ(error, "interrupted");
  }
  // The handler got the signal when it was let through.
  sigaction(SIGTERM, &old, nullptr);
  CHECK_EQ(contentOf(dir + "/out"), "old");
  CHECK_EQ(namesIn(dir), std::vector<std::string>(1, "out"));
}

TEST("the umask does not change the mode of a file that keeps another's") {
  const std::string dir = dirOf("output-umask");
  REQUIRE(ut::writeFile(dir + "/out", "old"));
  REQUIRE(chmod((dir + "/out").c_str(), 0640) == 0);
  platform::FileInfo old;
  REQUIRE(platform::getFileInfo(dir + "/out", false, old));
  const std::pair<uint64_t, uint64_t> replaced(old.device, old.file);
  util::OutputFile file;
  std::string error;
  const mode_t mask = umask(0477);
  const bool opened =
      file.open(dir + "/out", true, NoInputs, error, &replaced, true);
  umask(mask);
  REQUIRE(opened);
  platform::FileInfo info;
  REQUIRE(platform::getFileInfo(file.getTemporaryPath(), false, info));
  CHECK_EQ(info.mode, 0600u);
  CHECK(put(file, "new"));
  REQUIRE(file.sync(error));
  REQUIRE(file.commit(error));
  CHECK_EQ(contentOf(dir + "/out"), "new");
  REQUIRE(platform::getFileInfo(dir + "/out", false, info));
  CHECK_EQ(info.mode, 0640u);
}

TEST("a directory that cannot be written is an error") {
  const std::string dir = dirOf("output-nodir");
  util::OutputFile file;
  std::string error;
  CHECK(!file.open(dir + "/missing/out", false, NoInputs, error));
  CHECK_CONTAINS(error, "cannot create a file");
}

#endif
