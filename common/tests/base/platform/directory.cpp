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

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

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
    std::string target;
    CHECK(!directory.readSymlink(name, target));
    CHECK_EQ(errno, EINVAL);
    CHECK(!directory.removeFile(name));
    CHECK_EQ(errno, EINVAL);
    CHECK(!directory.removeDirectory(name));
    CHECK_EQ(errno, EINVAL);
    CHECK(!directory.setSymlinkModificationTime(name, 1));
    CHECK_EQ(errno, EINVAL);
    CHECK(!directory.renameEntry(name, "ok"));
    CHECK_EQ(errno, EINVAL);
    CHECK(!directory.renameEntry("victim", name));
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
  std::vector<std::string> list;
  std::string temp;
  uint64_t device = 0, file = 0;
  CHECK(!closed.listNames(list, 1000));
  CHECK_EQ(errno, EBADF);
  CHECK(!closed.makeTempFile(writer, temp));
  CHECK_EQ(errno, EBADF);
  CHECK(!closed.makeTempSymlink("x", temp));
  CHECK(!closed.renameEntry("a", "b"));
  CHECK_EQ(errno, EBADF);
  CHECK(!closed.getIdentity(device, file));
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
  platform::FileReader reader;
  REQUIRE(directory.openFile("moved", reader));
  CHECK(platform::setFileModificationTime(reader, 1000000000, 0));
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
  const UmaskScope scope(0777);

  // The umask is read once, on first use.
  if (platform::getUmask() != 0777)
    SKIP("the umask was read before; run without --no-fork");

  REQUIRE(directory.openRoot(root));
  REQUIRE(directory.makeChild("d", child));
  CHECK_EQ(statOf(root + "/d").st_mode & 07777, 0700u);
  REQUIRE(child.createFile("f", writer));
  CHECK(writer.write("abc", 3));
  CHECK(writer.close());
  CHECK(directory.openChild("d", again));
  CHECK_EQ(statOf(root + "/d/f").st_mode & 07777, 0600u);
}

TEST("Directory makes hard links, also of a symbolic link itself") {
  const std::string root = makeRoot("dir-hardlink");
  const std::string outside = makeRoot("dir-hardlink-outside");
  REQUIRE(ut::writeFile(outside + "/victim", "keep", 0644));
  REQUIRE(ut::writeFile(root + "/f", "x", 0644));
  REQUIRE(ut::makeSymlink(outside + "/victim", root + "/soft"));
  platform::Directory directory, other;
  REQUIRE(directory.openRoot(root));
  REQUIRE(directory.duplicate(other));
  REQUIRE(directory.makeHardLink(other, "f", "g"));
  CHECK_EQ(statOf(root + "/g").st_ino, statOf(root + "/f").st_ino);
  CHECK(!directory.makeHardLink(other, "f", "g"));
  CHECK_EQ(errno, EEXIST);
  CHECK(!directory.makeHardLink(other, "f", "a/b"));
  CHECK_EQ(errno, EINVAL);
  CHECK(!directory.makeHardLink(other, "..", "h"));
  CHECK_EQ(errno, EINVAL);
  // The link is linked, not what it points to.
  REQUIRE(directory.makeHardLink(other, "soft", "soft2"));
  struct stat info;
  REQUIRE(lstat((root + "/soft2").c_str(), &info) == 0);
  CHECK(S_ISLNK(info.st_mode));
  CHECK_EQ(statOf(outside + "/victim").st_nlink, 1u);

  // rename() over another name of the same file does nothing.
  std::string temporary;
  REQUIRE(directory.makeTempHardLink(other, "f", temporary));
  REQUIRE(directory.renameEntry(temporary, "g"));
  CHECK(ut::pathExists(root + "/" + temporary));
  CHECK(directory.removeFile(temporary));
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

TEST("Directory describes entries and link targets, deletes them") {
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
  std::string target;
  REQUIRE(directory.readSymlink("link", target));
  CHECK_EQ(target, "f");
  CHECK(!directory.readSymlink("f", target));
  CHECK_EQ(errno, EINVAL);
  CHECK(!directory.readSymlink("absent", target));
  CHECK_EQ(errno, ENOENT);
  CHECK(directory.removeFile("link"));
  CHECK(directory.removeFile("f"));
  CHECK(!directory.removeFile("f"));
  bool empty = false;
  // Only an empty directory, and no link to one.
  platform::Directory child;
  REQUIRE(directory.makeChild("d", child));
  REQUIRE(ut::writeFile(root + "/d/f", "x"));
  REQUIRE(ut::makeSymlink("d", root + "/link"));
  CHECK(!directory.removeDirectory("d"));
  CHECK(!directory.removeDirectory("link"));
  CHECK_EQ(errno, ENOTDIR);
  CHECK(!directory.removeDirectory("absent"));
  CHECK_EQ(errno, ENOENT);
  CHECK(child.removeFile("f"));
  CHECK(directory.removeDirectory("d"));
  CHECK(directory.removeFile("link"));
  REQUIRE(directory.isEmpty(empty));
  CHECK(empty);
}

TEST("Directory and FileReader tell the identity of what is open") {
  const std::string root = makeRoot("dir-identity");
  REQUIRE(ut::writeFile(root + "/f", "x"));
  REQUIRE(ut::makeSymlink("f", root + "/link"));
  REQUIRE(ut::makeDirs(root + "/sub"));
  platform::Directory directory, sub;
  platform::FileReader viaLink, plain;
  platform::FileInfo info;
  uint64_t device = 0, file = 0;
  REQUIRE(directory.openRoot(root));
  REQUIRE(directory.openChild("sub", sub));
  REQUIRE(sub.getIdentity(device, file));
  REQUIRE(directory.getInfo("sub", info));
  CHECK_EQ(device, info.device);
  CHECK_EQ(file, info.file);
  // A file that was opened through a link has the identity of the file,
  // not that of the link.
  REQUIRE(viaLink.open(root + "/link"));
  REQUIRE(plain.open(root + "/f"));
  REQUIRE(viaLink.getIdentity(device, file));
  REQUIRE(directory.getInfo("f", info));
  CHECK_EQ(device, info.device);
  CHECK_EQ(file, info.file);
  REQUIRE(directory.getInfo("link", info));
  CHECK(file != info.file || device != info.device);
  uint64_t otherDevice = 0, otherFile = 0;
  REQUIRE(plain.getIdentity(otherDevice, otherFile));
  CHECK_EQ(otherDevice, device);
  CHECK_EQ(otherFile, file);
  platform::FileReader closed;
  CHECK(!closed.getIdentity(device, file));
}

TEST("Directory creates temporary files and links under new names") {
  const std::string root = makeRoot("dir-temp");
  platform::Directory directory;
  platform::FileWriter writer;
  REQUIRE(directory.openRoot(root));
  std::vector<std::string> seen;

  for (int i = 0; i < 20; i++) {
    std::string name;
    REQUIRE(directory.makeTempFile(writer, name));
    CHECK(writer.isOpen());
    CHECK(writer.write("x", 1));
    CHECK(writer.close());
    CHECK_EQ(name.size(), 27u);
    CHECK_EQ(name.compare(0, 11, ".xc-unpack-"), 0);
    CHECK_EQ(name.find_first_not_of("0123456789abcdef", 11),
             std::string::npos);
    CHECK_EQ(statOf(root + "/" + name).st_mode & 07777, 0600u);
    seen.push_back(name);
    REQUIRE(directory.makeTempSymlink("../outside", name));
    CHECK_EQ(name.compare(0, 11, ".xc-unpack-"), 0);
    std::string target;
    REQUIRE(platform::readLink(root + "/" + name, target));
    CHECK_EQ(target, "../outside");
    seen.push_back(name);
  }

  // All 40 names are different.
  std::vector<std::string> sorted(seen);
  std::sort(sorted.begin(), sorted.end());
  CHECK(std::unique(sorted.begin(), sorted.end()) == sorted.end());
  std::vector<std::string> names;
  REQUIRE(directory.listNames(names, 1000000));
  CHECK_EQ(names.size(), 40u);
}

TEST("Directory renames over files and links and never follows them") {
  const std::string root = makeRoot("dir-rename");
  const std::string outside = makeRoot("dir-rename-outside");
  REQUIRE(ut::writeFile(outside + "/victim", "keep", 0644));
  REQUIRE(ut::writeFile(root + "/old", "old"));
  REQUIRE(ut::writeFile(root + "/new", "new"));
  REQUIRE(link((root + "/old").c_str(), (root + "/old-link").c_str()) == 0);
  REQUIRE(ut::makeSymlink(outside + "/victim", root + "/sym"));
  REQUIRE(ut::makeDirs(root + "/dir"));
  REQUIRE(ut::writeFile(root + "/f2", "f2"));
  platform::Directory directory;
  REQUIRE(directory.openRoot(root));

  // A file over a file: the other name of the old inode keeps the data.
  REQUIRE(directory.renameEntry("new", "old"));
  std::string data;
  REQUIRE(ut::readFile(root + "/old", data));
  CHECK_EQ(data, "new");
  REQUIRE(ut::readFile(root + "/old-link", data));
  CHECK_EQ(data, "old");
  CHECK(missing(root + "/new"));

  // A file over a link replaces the link; its target is not touched.
  REQUIRE(directory.renameEntry("f2", "sym"));
  CHECK(!S_ISLNK(statOf(root + "/sym").st_mode));
  REQUIRE(ut::readFile(outside + "/victim", data));
  CHECK_EQ(data, "keep");

  // A link is renamed itself.
  REQUIRE(ut::makeSymlink(outside + "/victim", root + "/l1"));
  REQUIRE(directory.renameEntry("l1", "l2"));
  CHECK(S_ISLNK(statOf(root + "/l2").st_mode));
  CHECK(missing(root + "/l1"));

  // Directories are not replaced by files, and the other way round.
  CHECK(!directory.renameEntry("old", "dir"));
  CHECK_EQ(errno, EISDIR);
  CHECK(!directory.renameEntry("dir", "old"));
  CHECK_EQ(errno, ENOTDIR);
  CHECK(S_ISDIR(statOf(root + "/dir").st_mode));
  REQUIRE(ut::readFile(root + "/old", data));
  CHECK_EQ(data, "new");
  CHECK(!directory.renameEntry("absent", "x"));
  CHECK_EQ(errno, ENOENT);
}

TEST("Directory lists names sorted, within a budget, without a leak") {
  const std::string root = makeRoot("dir-list");
  platform::Directory directory;
  REQUIRE(directory.openRoot(root));
  std::vector<std::string> names;
  REQUIRE(directory.listNames(names, 0));
  CHECK(names.empty());
  REQUIRE(ut::writeFile(root + "/b", "x"));
  REQUIRE(ut::writeFile(root + "/0", "x"));
  REQUIRE(ut::writeFile(root + "/.hidden", "x"));
  REQUIRE(ut::makeDirs(root + "/a"));
  REQUIRE(ut::makeSymlink("b", root + "/c"));
  REQUIRE(ut::writeFile(root + "/\xc3\xa9", "x"));
  REQUIRE(directory.listNames(names, 1000000));
  REQUIRE(names.size() == 6u);
  CHECK_EQ(names[0], ".hidden");
  CHECK_EQ(names[1], "0");
  CHECK_EQ(names[2], "a");
  CHECK_EQ(names[3], "b");
  CHECK_EQ(names[4], "c");
  CHECK_EQ(names[5], "\xc3\xa9");

  // Each name counts for its size and 64 bytes: ".hidden" is 71, "0" 65.
  std::vector<std::string> small;
  CHECK(!directory.listNames(small, 71 + 65 + 65 + 65 + 65 + 66 - 1));
  CHECK_EQ(errno, EFBIG);
  CHECK(small.empty());
  REQUIRE(directory.listNames(small, 71 + 65 + 65 + 65 + 65 + 66));
  CHECK_EQ(small.size(), 6u);

  // Listing does not move the position that another use of the descriptor
  // has, and does not leave a stream open.
  const int baseline = openDescriptors();

  for (int i = 0; i < 100; i++)
    REQUIRE(directory.listNames(names, 1000000));

  CHECK_EQ(openDescriptors(), baseline);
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

TEST("Directory and getFileInfo clamp times beyond the nanosecond range") {
  const int64_t max = std::numeric_limits<int64_t>::max();
  const int64_t min = std::numeric_limits<int64_t>::min();
  struct Case {
    int64_t seconds;
    uint32_t nanoseconds;
    int64_t expected;
  };
  // The year 2446 is what an archive set in a fuzz run (ext4 holds it).
  const Case cases[] = {{-1, 500000000, -500000000},
                        {9223372036, 854775807, max},
                        {9223372036, 854775808, max},
                        {15032385535, 0, max},
                        {-9223372037, 0, min}};
  const std::string root = makeRoot("dir-time-range");
  platform::Directory directory;
  REQUIRE(directory.openRoot(root));
  int tested = 0;

  for (const Case &c : cases) {
    const std::string name = std::to_string(c.seconds) + "." +
                             std::to_string(c.nanoseconds);
    platform::FileWriter writer;
    REQUIRE(directory.createFile(name, writer));
    const bool set =
        platform::setFileModificationTime(writer, c.seconds, c.nanoseconds);
    CHECK(writer.close());

    // Skip a time that the file system or time_t cannot hold.
    if (!set || static_cast<int64_t>(statOf(root + "/" + name).st_mtime) !=
                    c.seconds)
      continue;

    platform::FileInfo info;
    REQUIRE(directory.getInfo(name, info));
    CHECK_EQ(info.modificationTime, c.expected);
    REQUIRE(platform::getFileInfo(root + "/" + name, false, info));
    CHECK_EQ(info.modificationTime, c.expected);
    tested++;
  }

  // At least the time before 1970 fits everywhere.
  CHECK(tested >= 1);
}

TEST("Directory sets times that the system cannot take as an error") {
  const std::string root = makeRoot("dir-time");
  platform::Directory directory;
  REQUIRE(directory.openRoot(root));
  CHECK(!directory.setModificationTime(1, 1000000000u));
  CHECK_EQ(errno, EINVAL);
}

TEST("Directory and FileWriter set the owner and group") {
  const std::string root = makeRoot("dir-owner");
  platform::Directory directory;
  REQUIRE(directory.openRoot(root));
  const uint32_t user = platform::getUserId();
  const uint32_t group = platform::getGroupId();
  CHECK(directory.setOwner(user, group));
  platform::FileWriter writer;
  REQUIRE(directory.createFile("f", writer));
  CHECK(platform::setFileOwner(writer, user, group));
  REQUIRE(directory.makeSymlink("elsewhere", "l"));
  CHECK(directory.setSymlinkOwner("l", user, group));
  CHECK(!directory.setSymlinkOwner("../l", user, group));
  CHECK_EQ(errno, EINVAL);

  // Another owner is refused without the right to give files away.
  if (user != 0) {
    CHECK(!directory.setOwner(0, group));
    CHECK_EQ(errno, EPERM);
    CHECK(!platform::setFileOwner(writer, 0, group));
  }
}

TEST("a private temporary file has no name and can be read again") {
  platform::FileUpdater file;
  REQUIRE(platform::createPrivateTemporaryFile(file));
  struct stat info;
  REQUIRE(fstat(static_cast<int>(file.handle), &info) == 0);
  CHECK_EQ(info.st_nlink, 0u);
  CHECK_EQ(info.st_mode & 07777, 0600u);
  CHECK(file.write(0, "abcdef", 6));
  char buffer[8] = {0};
  size_t count = 0;
  REQUIRE(file.read(2, buffer, sizeof(buffer), count));
  CHECK_EQ(count, 4u);
  CHECK_EQ(std::string(buffer, count), "cdef");
}

#endif

TEST("listDirectory with a limit") {
  REQUIRE(ut::writeFile(ut::tmpDir() + "/a", "x"));
  REQUIRE(ut::writeFile(ut::tmpDir() + "/b", "x"));
  std::vector<platform::DirectoryEntry> entries;
  CHECK(platform::listDirectory(ut::tmpDir(), entries, 1) ==
        platform::LIST_TOO_MANY);
  CHECK(entries.empty());
  CHECK(platform::listDirectory(ut::tmpDir(), entries, 2) ==
        platform::LIST_OK);
  CHECK_EQ(entries.size(), 2u);
  CHECK(platform::listDirectory(ut::tmpDir() + "/none", entries, 2) ==
        platform::LIST_FAILED);
}
