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

// Directory of base/platform/directory.h.

#include <cerrno>
#include <cstring>
#include <string>

#include "common/base/platform/directory.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

#ifdef _WIN32

TEST("Directory says that Windows does not support it") {
  platform::Directory directory;
  CHECK(!directory.openRoot(ut::tmpDir()));
  CHECK_EQ(errno, ENOSYS);
  CHECK(!directory.isOpen());
}

#else

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

namespace {

struct stat statOf(const std::string &path) {
  struct stat st;
  memset(&st, 0, sizeof(st));
  REQUIRE(lstat(path.c_str(), &st) == 0);
  return st;
}

bool missing(const std::string &path) {
  struct stat st;
  return lstat(path.c_str(), &st) != 0 && errno == ENOENT;
}

// The number of descriptors that are open in this process.
int openDescriptors() {
  int count = 0;

  for (int i = 0; i < 1024; i++)
    count += fcntl(i, F_GETFD) != -1;

  return count;
}

// A new empty directory.
std::string makeRoot(const std::string &name) {
  const std::string root = ut::tmpDir() + "/" + name;
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root));
  return root;
}

// Restores the umask at the end of the scope.
class UmaskScope {
public:
  explicit UmaskScope(mode_t mask) : old(umask(mask)) {}
  ~UmaskScope() { umask(old); }

private:
  mode_t old;
};

} // unnamed namespace

TEST("Directory refuses a root that is not a directory or is a link") {
  const std::string root = makeRoot("dir-root");
  REQUIRE(ut::makeDirs(root + "/real"));
  REQUIRE(ut::writeFile(root + "/file", "x"));
  REQUIRE(ut::makeSymlink("real", root + "/link"));
  REQUIRE(ut::makeSymlink("nowhere", root + "/dangling"));
  platform::Directory directory;
  CHECK(!directory.openRoot(root + "/link"));
  CHECK(!directory.isOpen());
  CHECK(!directory.openRoot(root + "/dangling"));
  CHECK(!directory.openRoot(root + "/file"));
  CHECK_EQ(errno, ENOTDIR);
  CHECK(!directory.openRoot(root + "/absent"));
  CHECK_EQ(errno, ENOENT);
  CHECK(!directory.openRoot(""));
  CHECK(directory.openRoot(root + "/real"));
  CHECK(directory.isOpen());
  // A link in the ancestors is resolved.
  REQUIRE(ut::makeSymlink("real", root + "/up"));
  CHECK(directory.openRoot(root + "/up/../real"));
}

TEST("Directory validates the name in every call") {
  const std::string root = makeRoot("dir-names");
  REQUIRE(ut::writeFile(root + "/victim", "v"));
  platform::Directory directory, child;
  platform::FileWriter writer;
  platform::FileReader reader;
  platform::FileInfo info;
  bool empty = false;
  REQUIRE(directory.openRoot(root));
  const std::string embedded("a\0b", 3);
  const std::string names[] = {"",           ".",    "..",
                               "a/b",        "/abs", "../victim",
                               "a/",         embedded};

  for (const std::string &name : names) {
    CHECK(!platform::isValidDirectoryEntryName(name));
    errno = 0;
    CHECK(!directory.openChild(name, child));
    CHECK_EQ(errno, EINVAL);
    CHECK(!directory.makeChild(name, child));
    CHECK_EQ(errno, EINVAL);
    CHECK(!directory.createFile(name, writer));
    CHECK_EQ(errno, EINVAL);
    CHECK(!directory.openFile(name, reader));
    CHECK_EQ(errno, EINVAL);
    CHECK(!directory.makeSymlink("x", name));
    CHECK_EQ(errno, EINVAL);
    CHECK(!directory.getInfo(name, info));
    CHECK_EQ(errno, EINVAL);
    CHECK(!directory.removeFile(name));
    CHECK_EQ(errno, EINVAL);
    CHECK(!directory.setSymlinkModificationTime(name, 1));
    CHECK_EQ(errno, EINVAL);
  }

  CHECK(platform::isValidDirectoryEntryName("a b"));
  CHECK(platform::isValidDirectoryEntryName("..."));
  CHECK(platform::isValidDirectoryEntryName("a\\b:c"));
  CHECK(directory.isEmpty(empty));
  CHECK(!empty); // "victim"
  std::string data;
  REQUIRE(ut::readFile(root + "/victim", data));
  CHECK_EQ(data, "v");

  // A directory that is not open.
  platform::Directory closed;
  CHECK(!closed.openChild("a", child));
  CHECK_EQ(errno, EBADF);
  CHECK(!closed.createFile("a", writer));
  CHECK(!closed.isEmpty(empty));
  CHECK(!closed.setMode(0700));
  CHECK(!closed.setModificationTime(1));
}

TEST("Directory creates directories and refuses what is there") {
  const std::string root = makeRoot("dir-make");
  const std::string outside = makeRoot("dir-make-outside");
  REQUIRE(ut::writeFile(root + "/file", "x"));
  REQUIRE(ut::makeSymlink(outside, root + "/link"));
  REQUIRE(ut::makeSymlink("absent", root + "/dangling"));
  platform::Directory directory, child, grandchild;
  REQUIRE(directory.openRoot(root));
  REQUIRE(directory.makeChild("new", child));
  CHECK(child.isOpen());
  CHECK_EQ(statOf(root + "/new").st_mode & 07777, 0700u);
  REQUIRE(child.makeChild("inner", grandchild));
  CHECK(S_ISDIR(statOf(root + "/new/inner").st_mode));

  CHECK(!directory.makeChild("new", child));
  CHECK_EQ(errno, EEXIST);
  CHECK(!directory.makeChild("file", child));
  CHECK_EQ(errno, EEXIST);
  CHECK(!directory.makeChild("link", child));
  CHECK_EQ(errno, EEXIST);
  CHECK(!directory.makeChild("dangling", child));
  CHECK_EQ(errno, EEXIST);
  CHECK(missing(root + "/absent"));

  CHECK(directory.openChild("new", child));
  CHECK(!directory.openChild("file", child));
  CHECK_EQ(errno, ENOTDIR);
  CHECK(!directory.openChild("link", child));
  CHECK(!directory.openChild("dangling", child));
  CHECK(!directory.openChild("absent", child));
  CHECK_EQ(errno, ENOENT);

  // Nothing was created below the target of the link.
  bool empty = false;
  platform::Directory other;
  REQUIRE(other.openRoot(outside));
  REQUIRE(other.isEmpty(empty));
  CHECK(empty);
}

TEST("Directory creates files exclusively and never follows a link") {
  const std::string root = makeRoot("dir-create");
  const std::string outside = makeRoot("dir-create-outside");
  REQUIRE(ut::writeFile(outside + "/victim", "keep", 0644));
  REQUIRE(ut::makeSymlink(outside + "/victim", root + "/link"));
  REQUIRE(ut::makeSymlink(outside + "/new", root + "/dangling"));
  REQUIRE(ut::makeDirs(root + "/sub"));
  platform::Directory directory;
  platform::FileWriter writer;
  REQUIRE(directory.openRoot(root));
  REQUIRE(directory.createFile("a", writer));
  CHECK(writer.write("data", 4));
  CHECK_EQ(writer.getWritten(), 4u);
  CHECK(writer.close());
  CHECK_EQ(statOf(root + "/a").st_mode & 07777, 0600u);

  CHECK(!directory.createFile("a", writer));
  CHECK_EQ(errno, EEXIST);
  CHECK(!directory.createFile("link", writer));
  CHECK_EQ(errno, EEXIST);
  CHECK(!directory.createFile("dangling", writer));
  CHECK_EQ(errno, EEXIST);
  CHECK(!directory.createFile("sub", writer));
  CHECK_EQ(errno, EEXIST);
  CHECK(!writer.isOpen());
  CHECK(missing(outside + "/new"));
  std::string data;
  REQUIRE(ut::readFile(outside + "/victim", data));
  CHECK_EQ(data, "keep");
  REQUIRE(ut::readFile(root + "/a", data));
  CHECK_EQ(data, "data");
}

TEST("Directory creates symbolic links as stored and sets their time") {
  const std::string root = makeRoot("dir-symlink");
  platform::Directory directory;
  REQUIRE(directory.openRoot(root));
  REQUIRE(directory.makeSymlink("../../outside/x", "up"));
  CHECK(directory.makeSymlink("a", "up") == false);
  CHECK_EQ(errno, EEXIST);
  std::string target;
  REQUIRE(platform::readLink(root + "/up", target));
  CHECK_EQ(target, "../../outside/x");
  CHECK(directory.setSymlinkModificationTime("up", 1000000000, 0));
  const struct stat st = statOf(root + "/up");
  CHECK_EQ(static_cast<long long>(st.st_mtime), 1000000000LL);
  // The target of the link was not followed.
  CHECK(!directory.setSymlinkModificationTime("absent", 1));
  CHECK_EQ(errno, ENOENT);
}

TEST("Directory sets the metadata of a file through its descriptor") {
  const std::string root = makeRoot("dir-metadata");
  const std::string outside = makeRoot("dir-metadata-outside");
  REQUIRE(ut::writeFile(outside + "/victim", "keep", 0644));
  const struct stat before = statOf(outside + "/victim");
  platform::Directory directory;
  platform::FileWriter writer;
  REQUIRE(directory.openRoot(root));
  REQUIRE(directory.createFile("f", writer));
  CHECK(writer.write("x", 1));

  // The name is replaced by a hard link to a file outside, as another
  // process could do. The open file is changed, the other one is not.
  REQUIRE(rename((root + "/f").c_str(), (root + "/moved").c_str()) == 0);
  REQUIRE(link((outside + "/victim").c_str(), (root + "/f").c_str()) == 0);
  CHECK(platform::setFileMode(writer, 0640));
  CHECK(platform::setFileModificationTime(writer, 1000000000, 0));
  CHECK(writer.close());
  const mode_t mask = platform::getUmask();
  CHECK_EQ(statOf(root + "/moved").st_mode & 07777,
           static_cast<unsigned>(0640 & ~mask));
  CHECK_EQ(static_cast<long long>(statOf(root + "/moved").st_mtime),
           1000000000LL);
  const struct stat after = statOf(outside + "/victim");
  CHECK_EQ(after.st_mode, before.st_mode);
  CHECK_EQ(static_cast<long long>(after.st_mtime),
           static_cast<long long>(before.st_mtime));

  // The special bits are never set.
  REQUIRE(directory.createFile("s", writer));
  CHECK(platform::setFileMode(writer, 07777));
  CHECK(writer.close());
  CHECK_EQ(statOf(root + "/s").st_mode & 07777,
           static_cast<unsigned>(0777 & ~mask));
  CHECK(!platform::setFileMode(writer, 0644));
  CHECK_EQ(errno, EBADF);
}

TEST("Directory sets the mode and the time of a directory") {
  const std::string root = makeRoot("dir-modes");
  const unsigned rootMode = statOf(root).st_mode & 07777;
  platform::Directory directory, child;
  REQUIRE(directory.openRoot(root));
  REQUIRE(directory.makeChild("d", child));
  CHECK(child.setMode(0750));
  CHECK(child.setModificationTime(1000000000, 0));
  CHECK_EQ(statOf(root + "/d").st_mode & 07777,
           static_cast<unsigned>(0750 & ~platform::getUmask()));
  CHECK_EQ(static_cast<long long>(statOf(root + "/d").st_mtime),
           1000000000LL);
  // The mode of the root stays as it was.
  CHECK_EQ(statOf(root).st_mode & 07777, rootMode);
}

TEST("Directory works with a umask that removes the owner bits") {
  const std::string root = makeRoot("dir-umask");
  platform::Directory directory, child, again;
  platform::FileWriter writer;
  REQUIRE(directory.openRoot(root));
  const UmaskScope scope(0777);
  REQUIRE(directory.makeChild("d", child));
  CHECK_EQ(statOf(root + "/d").st_mode & 07777, 0700u);
  REQUIRE(child.createFile("f", writer));
  CHECK(writer.write("abc", 3));
  CHECK(writer.close());
  CHECK(directory.openChild("d", again));
  CHECK_EQ(statOf(root + "/d/f").st_mode & 07777, 0600u);
}

TEST("Directory leaves a directory without permissions to the caller") {
  const std::string root = makeRoot("dir-zero");
  platform::Directory directory, child, again;
  platform::FileWriter writer;
  REQUIRE(directory.openRoot(root));
  REQUIRE(directory.makeChild("d", child));
  REQUIRE(child.createFile("f", writer));
  CHECK(writer.close());
  CHECK(child.setMode(0));
  CHECK_EQ(statOf(root + "/d").st_mode & 07777, 0u);

  // The descriptor of the directory keeps working; the name does not for
  // other users.
  if (geteuid() != 0) {
    CHECK(!directory.openChild("d", again));
    CHECK_EQ(errno, EACCES);
  }

  // Restore it so that the test directory can be deleted.
  CHECK(child.setMode(0700));
}

TEST("Directory reads files it created and refuses links and directories") {
  const std::string root = makeRoot("dir-read");
  REQUIRE(ut::writeFile(root + "/f", "hello"));
  REQUIRE(ut::makeSymlink("f", root + "/link"));
  REQUIRE(ut::makeDirs(root + "/d"));
  platform::Directory directory;
  platform::FileReader reader;
  REQUIRE(directory.openRoot(root));
  REQUIRE(directory.openFile("f", reader));
  CHECK_EQ(reader.getSize(), 5u);
  char buffer[8];
  size_t count = 0;
  REQUIRE(reader.read(1, buffer, sizeof(buffer), count));
  CHECK_EQ(count, 4u);
  CHECK(!directory.openFile("link", reader));
  CHECK(!directory.openFile("d", reader));
  CHECK(!directory.openFile("absent", reader));
  CHECK_EQ(errno, ENOENT);
}

TEST("Directory describes entries without following links, deletes them") {
  const std::string root = makeRoot("dir-info");
  REQUIRE(ut::writeFile(root + "/f", "hello"));
  REQUIRE(ut::makeSymlink("f", root + "/link"));
  platform::Directory directory;
  platform::FileInfo info;
  REQUIRE(directory.openRoot(root));
  REQUIRE(directory.getInfo("link", info));
  CHECK_EQ(info.type, platform::FILE_SYMLINK);
  REQUIRE(directory.getInfo("f", info));
  CHECK_EQ(info.type, platform::FILE_REGULAR);
  CHECK_EQ(info.size, 5u);
  CHECK(!directory.getInfo("absent", info));
  CHECK_EQ(errno, ENOENT);
  CHECK(directory.removeFile("link"));
  CHECK(directory.removeFile("f"));
  CHECK(!directory.removeFile("f"));
  bool empty = false;
  REQUIRE(directory.isEmpty(empty));
  CHECK(empty);
}

TEST("Directory does not leak descriptors") {
  const std::string root = makeRoot("dir-leak");
  REQUIRE(ut::makeDirs(root + "/a/b/c"));
  REQUIRE(ut::writeFile(root + "/a/file", "x"));
  const int baseline = openDescriptors();

  for (int round = 0; round < 50; round++) {
    platform::Directory directory, current, next;
    platform::FileWriter writer;
    platform::FileReader reader;
    bool empty = false;
    REQUIRE(directory.openRoot(root));
    REQUIRE(directory.openChild("a", current));
    REQUIRE(current.openChild("b", next));
    current.swap(next);
    REQUIRE(current.openChild("c", next));
    CHECK(!current.openChild("nothing", next));
    CHECK(!current.createFile("../x", writer));
    CHECK(!directory.makeChild("a", next));
    CHECK(!directory.createFile("a", writer));
    CHECK(directory.openChild("a", current));
    CHECK(current.openFile("file", reader));
    CHECK(!current.openFile("b", reader));
    CHECK(directory.isEmpty(empty));
    // The root, the current and the next directory, and the reader.
    CHECK_EQ(openDescriptors(), baseline + 4);
  }

  CHECK_EQ(openDescriptors(), baseline);
}

TEST("Directory sets times that the system cannot take as an error") {
  const std::string root = makeRoot("dir-time");
  platform::Directory directory;
  REQUIRE(directory.openRoot(root));
  CHECK(!directory.setModificationTime(1, 1000000000u));
  CHECK_EQ(errno, EINVAL);
}

#endif
