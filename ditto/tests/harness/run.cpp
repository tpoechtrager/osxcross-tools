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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#include "harness/run.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <climits>
#include <sstream>

#include "common/base/platform/attributes.h"
#include "common/base/platform/platform.h"
#include "program/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

Sandbox::Sandbox() { enter("sandbox"); }

Sandbox::Sandbox(const std::string &name) { enter(name); }

void Sandbox::enter(const std::string &name) {
  char buffer[PATH_MAX];
  REQUIRE(getcwd(buffer, sizeof(buffer)) != nullptr);
  previous = buffer;
  path = ut::tmpDir() + "/" + name;
  ut::removeAll(path);
  REQUIRE(ut::makeDirs(path));
  REQUIRE(chdir(path.c_str()) == 0);
}

Sandbox::~Sandbox() { CHECK(chdir(previous.c_str()) == 0); }

Result run(const std::vector<std::string> &args, const std::string &input) {
  std::istringstream in(input);
  std::ostringstream out, err;
  Result result;
  result.status = program::run(args, in, out, err);
  result.out = out.str();
  result.err = err.str();
  return result;
}

void succeed(const std::vector<std::string> &args) {
  const Result result = run(args);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.status, 0);
}

void fail(const std::vector<std::string> &args, const std::string &message) {
  const Result result = run(args);
  CHECK_EQ(result.err, message);
  CHECK_EQ(result.status, 1);
}

namespace {

void makeParent(const std::string &path) {
  const size_t slash = path.rfind('/');

  if (slash != std::string::npos)
    REQUIRE(ut::makeDirs(path.substr(0, slash)));
}

} // unnamed namespace

void write(const std::string &path, const std::string &content,
           unsigned mode) {
  makeParent(path);
  REQUIRE(ut::writeFile(path, content));
  REQUIRE(chmod(path.c_str(), mode) == 0);
}

std::string read(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

void makeDirectory(const std::string &path) { REQUIRE(ut::makeDirs(path)); }

void makeLink(const std::string &target, const std::string &path) {
  makeParent(path);
  REQUIRE(symlink(target.c_str(), path.c_str()) == 0);
}

void makeHardLink(const std::string &from, const std::string &path) {
  makeParent(path);
  REQUIRE(link(from.c_str(), path.c_str()) == 0);
}

bool exists(const std::string &path) {
  struct stat info;
  return lstat(path.c_str(), &info) == 0;
}

std::string linkTarget(const std::string &path) {
  char buffer[PATH_MAX];
  const ssize_t size = readlink(path.c_str(), buffer, sizeof(buffer));
  return size < 0 ? std::string() : std::string(buffer, size);
}

unsigned modeOf(const std::string &path) {
  struct stat info;
  REQUIRE(lstat(path.c_str(), &info) == 0);
  return info.st_mode & 07777;
}

bool sameFile(const std::string &first, const std::string &second) {
  struct stat a, b;
  REQUIRE(lstat(first.c_str(), &a) == 0);
  REQUIRE(lstat(second.c_str(), &b) == 0);
  return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

void setTime(const std::string &path, long seconds, long nanoseconds) {
  struct timespec times[2];
  times[0].tv_sec = times[1].tv_sec = seconds;
  times[0].tv_nsec = times[1].tv_nsec = nanoseconds;
  REQUIRE(utimensat(AT_FDCWD, path.c_str(), times, AT_SYMLINK_NOFOLLOW) == 0);
}

std::string timeOf(const std::string &path) {
  platform::FileInfo info;
  REQUIRE(platform::getFileInfo(path, false, info));
  return std::to_string(info.modificationTime / 1000000000) + "." +
         std::to_string(info.modificationTime % 1000000000);
}

std::string tree(const std::string &root) {
  std::vector<platform::DirectoryEntry> entries;
  REQUIRE(platform::listDirectory(root, entries));
  std::string result;

  for (const platform::DirectoryEntry &entry : entries) {
    const std::string path = root + "/" + entry.name;
    result += (result.empty() ? "" : " ") + entry.name;

    if (entry.type == platform::FILE_SYMLINK) {
      result += "@";
    } else if (entry.type == platform::FILE_DIRECTORY) {
      result += "/";
      std::istringstream below(tree(path));
      std::string name;

      while (below >> name)
        result += " " + entry.name + "/" + name;
    }
  }

  return result;
}

bool setAttribute(const std::string &path, const std::string &name,
                  const std::string &value) {
  return platform::writeEntryAttribute(
      path, name, std::vector<uint8_t>(value.begin(), value.end()));
}

std::string attributes(const std::string &path) {
  std::vector<std::string> names;
  REQUIRE(platform::listAttributes(path, names));
  std::string result;

  for (const std::string &name : names) {
    std::vector<uint8_t> data;
    REQUIRE(platform::readEntryAttribute(path, name, data));
    result += (result.empty() ? "" : " ") + name + "=" +
              std::string(data.begin(), data.end());
  }

  return result;
}

} // namespace harness
