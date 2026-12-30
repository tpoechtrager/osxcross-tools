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

// Replacing files: createReplacement(), makeHardLink(), SignalBlock and
// util::replaceFile().

#include <cerrno>
#include <csignal>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#if defined(__APPLE__) || defined(__linux__)
#include <sys/xattr.h>
#elif defined(__FreeBSD__)
#include <sys/types.h>
#include <sys/extattr.h>
#endif

#include "common/base/platform/directory.h"
#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace {

std::string read(const std::string &path) {
  std::string data;
  REQUIRE(ut::readFile(path, data));
  return data;
}

unsigned getMode(const std::string &path) {
  struct stat st;
  REQUIRE(!stat(path.c_str(), &st));
  return st.st_mode & 07777;
}

// Names without the "user." of Linux.
bool setAttribute(const std::string &path, const std::string &name,
                  const std::string &value) {
#if defined(__APPLE__)
  return !setxattr(path.c_str(), name.c_str(), value.data(), value.size(), 0,
                   0);
#elif defined(__linux__)
  return !setxattr(path.c_str(), ("user." + name).c_str(), value.data(),
                   value.size(), 0);
#elif defined(__FreeBSD__)
  return extattr_set_file(path.c_str(), EXTATTR_NAMESPACE_USER, name.c_str(),
                          value.data(), value.size()) ==
         static_cast<ssize_t>(value.size());
#else
  (void)path;
  (void)name;
  (void)value;
  return false;
#endif
}

std::string getAttribute(const std::string &path, const std::string &name) {
  char buffer[64];
  ssize_t size = -1;
#if defined(__APPLE__)
  size = getxattr(path.c_str(), name.c_str(), buffer, sizeof(buffer), 0, 0);
#elif defined(__linux__)
  size = getxattr(path.c_str(), ("user." + name).c_str(), buffer,
                  sizeof(buffer));
#elif defined(__FreeBSD__)
  size = extattr_get_file(path.c_str(), EXTATTR_NAMESPACE_USER, name.c_str(),
                          buffer, sizeof(buffer));
#else
  (void)path;
  (void)name;
  (void)buffer;
#endif
  return size < 0 ? "none" : std::string(buffer, static_cast<size_t>(size));
}

// Every file in the directory of the test.
std::string list() {
  std::vector<std::string> names;
  std::string text;
  REQUIRE(util::listDirectory(ut::tmpDir(), names));

  for (const std::string &name : names)
    text += name + " ";

  return text;
}

} // unnamed namespace

TEST("replaceFile keeps the mode and follows a link") {
  const std::string path = ut::tmpDir() + "/file";
  const std::string link = ut::tmpDir() + "/link";
  REQUIRE(ut::writeFile(path, "old", 0751));
  REQUIRE(ut::makeSymlink("file", link));
  REQUIRE(util::replaceFile(link, util::toBytes(std::string("new"))));
  CHECK_EQ(read(path), "new");
  CHECK_EQ(getMode(path), 0751u);
  CHECK(util::isSymlink(link));
  CHECK_EQ(list(), "file link ");

  // The owner stays, and so do these.
  REQUIRE(!chmod(path.c_str(), 06755));

  if (getMode(path) == 06755) {
    REQUIRE(util::replaceFile(path, util::toBytes(std::string("more"))));
    CHECK_EQ(getMode(path), 06755u);
  }

  // A new file, and one with the longest name.
  const mode_t mask = umask(027);
  const std::string fresh = ut::tmpDir() + "/" + std::string(255, 'n');
  REQUIRE(util::replaceFile(fresh, util::toBytes(std::string("1"))));
  umask(mask);
  CHECK_EQ(getMode(fresh), 0640u);
  REQUIRE(util::replaceFile(fresh, util::toBytes(std::string("2"))));
  CHECK_EQ(read(fresh), "2");
  CHECK(!util::replaceFile(ut::tmpDir() + "/missing/file", util::Bytes()));
}

TEST("replaceFile leaves the file after an error") {
  const std::string dir = ut::tmpDir() + "/dir";
  const std::string path = dir + "/file";
  const std::string old(5000, 'o');
  const util::Bytes data(200000, 'n');
  REQUIRE(ut::makeDirs(dir));
  REQUIRE(ut::writeFile(path, old));

  EXPECT_EXIT(0, "") {
    struct rlimit limit = {8192, 8192};
    signal(SIGXFSZ, SIG_IGN);
    REQUIRE(!setrlimit(RLIMIT_FSIZE, &limit));
    CHECK(!util::replaceFile(path, data));
    CHECK_EQ(errno, EFBIG);
  };
  CHECK(read(path) == old);
  std::vector<std::string> names;
  REQUIRE(util::listDirectory(dir, names));
  CHECK_EQ(names.size(), 1u);

  if (geteuid() == 0)
    SKIP("root can write to every directory");

  // It is not overwritten in place, where an error would destroy it.
  REQUIRE(!chmod(dir.c_str(), 0555));
  const bool replaced = util::replaceFile(path, data);
  const int error = errno;
  chmod(dir.c_str(), 0755);
  CHECK(!replaced);
  CHECK_EQ(error, EACCES);
  CHECK(read(path) == old);
}

TEST("replaceFile keeps the extended attributes") {
  const std::string path = ut::tmpDir() + "/file";
  REQUIRE(ut::writeFile(path, "old"));

  if (!setAttribute(path, "org.example.note", "keep"))
    SKIP("no extended attributes in the file system of the test");

  REQUIRE(setAttribute(path, "org.example.empty", ""));
  REQUIRE(setAttribute(path, "com.apple.cs.CodeSignature", "old"));
  REQUIRE(util::replaceFile(path, util::toBytes(std::string("new"))));
  CHECK_EQ(read(path), "new");
  CHECK_EQ(getAttribute(path, "org.example.note"), "keep");
  CHECK_EQ(getAttribute(path, "org.example.empty"), "");
  CHECK_EQ(getAttribute(path, "com.apple.cs.CodeSignature"), "none");

  // Of a read-only file, too.
  REQUIRE(!chmod(path.c_str(), 0555));
  REQUIRE(util::replaceFile(path, util::toBytes(std::string("newer"))));
  CHECK_EQ(read(path), "newer");
  CHECK_EQ(getMode(path), 0555u);
  CHECK_EQ(getAttribute(path, "org.example.note"), "keep");
}

TEST("replaceFile sets attributes") {
  const std::string path = ut::tmpDir() + "/file";
  REQUIRE(ut::writeFile(path, "old"));

  if (!setAttribute(path, "org.example.note", "keep")) {
    CHECK(!util::replaceFile(path, util::Bytes(), {{"org.example.a", {1}}}));
    CHECK_EQ(errno, ENOTSUP);
    CHECK_EQ(read(path), "old");
    CHECK_EQ(list(), "file ");
    SKIP("no extended attributes in the file system of the test");
  }

  const util::Bytes value = util::toBytes(std::string("text"));
  REQUIRE(!chmod(path.c_str(), 0555));
  REQUIRE(util::replaceFile(path, util::toBytes(std::string("new")),
                            {{"com.apple.cs.CodeDirectory", value},
                             {"com.apple.cs.CodeSignature", {}}}));
  CHECK_EQ(getMode(path), 0555u);
  CHECK_EQ(getAttribute(path, "org.example.note"), "keep");
  CHECK_EQ(getAttribute(path, "com.apple.cs.CodeSignature"), "");

  util::Bytes data(3, 0);
  REQUIRE(platform::getAttribute(path, "com.apple.cs.CodeDirectory", data));
  CHECK(data == value);
  REQUIRE(platform::getAttribute(path, "com.apple.cs.CodeSignature", data));
  CHECK(data.empty());
  CHECK(!platform::getAttribute(path, "com.apple.cs.Missing", data));
  CHECK_EQ(errno, ENOENT);
  CHECK(!platform::getAttribute(path + "x", "org.example.note", data));

#ifdef __linux__
  // The kernel allows 64 KB. The old file stays.
  CHECK(!util::replaceFile(path, util::Bytes(),
                           {{"org.example.big", util::Bytes(70000)}}));
  CHECK_EQ(read(path), "new");
  CHECK_EQ(list(), "file ");
#endif
}

TEST("replaceFile and the owner of the file") {
  if (geteuid() != 0)
    SKIP("needs root, such as that of unshare --map-auto --map-root-user");

  const std::string path = ut::tmpDir() + "/file";
  struct stat st;
  REQUIRE(ut::writeFile(path, "old"));
  REQUIRE(!chown(path.c_str(), 1, 1));
  REQUIRE(!chmod(path.c_str(), 06755));
  REQUIRE(util::replaceFile(path, util::toBytes(std::string("new"))));
  REQUIRE(!stat(path.c_str(), &st));
  CHECK_EQ(st.st_uid, 1u);
  CHECK_EQ(st.st_gid, 1u);
  CHECK_EQ(st.st_mode & 07777, 06755u);

  // Another user gets the file, but not with the rights of the owner.
  REQUIRE(!chmod(ut::tmpDir().c_str(), 0777));
  EXPECT_EXIT(0, "") {
    REQUIRE(!chdir(ut::tmpDir().c_str()));
    REQUIRE(!setgid(2));
    REQUIRE(!setuid(2));
    CHECK(platform::createReplacement("file", "new", util::Bytes()));
  };
  REQUIRE(!stat((ut::tmpDir() + "/new").c_str(), &st));
  CHECK_EQ(st.st_uid, 2u);
  CHECK_EQ(st.st_gid, 2u);
  CHECK_EQ(st.st_mode & 07777, 0755u);
}

TEST("fillReplacement gives a new file the metadata of the old one") {
  const std::string path = ut::tmpDir() + "/file";
  REQUIRE(ut::writeFile(path, "old"));
  REQUIRE(!chmod(path.c_str(), 0751));
  const bool attributes = setAttribute(path, "org.example.kept", "value");

  platform::Directory directory;
  platform::FileReader original;
  platform::FileWriter writer;
  REQUIRE(directory.openRoot(ut::tmpDir()));
  REQUIRE(directory.openFile("file", original));
  REQUIRE(directory.createFile("new", writer));
  const auto content = [](platform::FileWriter &file) {
    return file.write("new", 3);
  };
  REQUIRE(platform::fillReplacement(original, writer, content));
  REQUIRE(writer.close());
  CHECK_EQ(read(ut::tmpDir() + "/new"), "new");
  CHECK_EQ(getMode(ut::tmpDir() + "/new"), 0751u);

  if (attributes)
    CHECK_EQ(getAttribute(ut::tmpDir() + "/new", "org.example.kept"), "value");

  // Without a file to replace, the mode stays that of the new file.
  platform::FileReader none;
  REQUIRE(directory.createFile("other", writer));
  REQUIRE(platform::fillReplacement(none, writer, content));
  REQUIRE(writer.close());
  CHECK_EQ(getMode(ut::tmpDir() + "/other"), 0600u);
}

TEST("makeHardLink gives a file a second name") {
  const std::string path = ut::tmpDir() + "/file";
  const std::string other = ut::tmpDir() + "/other";
  REQUIRE(ut::writeFile(path, "text"));

  if (!platform::makeHardLink(path, other))
    SKIP("no hard links in the file system of the test");

  platform::FileInfo info;
  REQUIRE(platform::getFileInfo(path, false, info));
  CHECK_EQ(info.linkCount, 2u);
  CHECK(!platform::makeHardLink(path, other));
  CHECK_EQ(errno, EEXIST);

  // A new file takes one name, the old content keeps the other.
  REQUIRE(util::replaceFile(path, util::toBytes(std::string("new"))));
  CHECK_EQ(read(other), "text");
  REQUIRE(platform::renameFileOver(other, path));
  CHECK_EQ(read(path), "text");
  CHECK_EQ(list(), "file ");
}

TEST("SignalBlock holds signals back") {
  for (int number : {SIGINT, SIGTERM, SIGHUP, SIGPIPE}) {
    ut::Context context(std::to_string(number));
    const std::string path = ut::tmpDir() + "/done";
    ut::removeAll(path);
    const pid_t child = fork();
    REQUIRE(child >= 0);

    if (!child) {
      {
        signal(number, SIG_DFL);
        platform::SignalBlock block;
        bool ok = !block.isPending();
        raise(number);
        ok = ok && block.isPending();
        ut::writeFile(path, ok ? "yes" : "no");
      }

      _exit(1);
    }

    int status = 0;
    REQUIRE(waitpid(child, &status, 0) == child);
    CHECK(WIFSIGNALED(status) && WTERMSIG(status) == number);
    CHECK_EQ(read(path), "yes");
  }

  // A signal that is ignored, as after nohup, does not count.
  void (*const old)(int) = signal(SIGHUP, SIG_IGN);
  {
    platform::SignalBlock block;
    raise(SIGHUP);
    CHECK(!block.isPending());
  }
  signal(SIGHUP, old);
}

TEST("FileUpdater writes into a file") {
  const std::string path = ut::tmpDir() + "/file";
  REQUIRE(ut::writeFile(path, "0123456789"));
  platform::FileUpdater file;
  REQUIRE(file.open(path));
  REQUIRE(file.write(2, "ab", 2));
  REQUIRE(file.write(12, "cd", 2));
  REQUIRE(file.sync());
  CHECK_EQ(read(path), std::string("01ab456789\0\0cd", 14));
  REQUIRE(file.resize(3));
  CHECK_EQ(read(path), "01a");
}

TEST("FileUpdater refuses files that have to be replaced") {
  const std::string path = ut::tmpDir() + "/file";
  REQUIRE(ut::writeFile(path, "old"));
  platform::FileUpdater file;

  CHECK(!file.open(ut::tmpDir()));
  CHECK(!file.open(path + "x"));

  const std::string other = ut::tmpDir() + "/other";
  REQUIRE(!link(path.c_str(), other.c_str()));
  CHECK(!file.open(path));
  CHECK_EQ(errno, ENOTSUP);
  REQUIRE(!unlink(other.c_str()));

  REQUIRE(!chmod(path.c_str(), 04755));
  CHECK(!file.open(path));
  REQUIRE(!chmod(path.c_str(), 0644));
  CHECK(file.open(path));

  if (setAttribute(path, "com.apple.cs.CodeDirectory", "x"))
    CHECK(!file.open(path));
}

TEST("replaceFile with a function that writes the data") {
  const std::string path = ut::tmpDir() + "/file";
  REQUIRE(ut::writeFile(path, "old"));
  const auto write = [](platform::FileWriter &writer) {
    return writer.write("new ", 4) && writer.write("data", 4);
  };
  REQUIRE(util::replaceFile(path, write));
  CHECK_EQ(read(path), "new data");

  CHECK(!util::replaceFile(path, [](platform::FileWriter &) {
    errno = EIO;
    return false;
  }));
  CHECK_EQ(errno, EIO);
  CHECK_EQ(read(path), "new data");
}
