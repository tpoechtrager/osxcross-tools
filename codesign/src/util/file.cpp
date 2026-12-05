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

#include "util/file.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace util {

namespace {

bool writeAll(int fd, const Bytes &data) {
  size_t done = 0;

  while (done < data.size()) {
    const ssize_t written = write(fd, data.data() + done, data.size() - done);

    if (written < 0) {
      if (errno == EINTR)
        continue;

      return false;
    }

    done += static_cast<size_t>(written);
  }

  return true;
}

} // unnamed namespace

bool readFile(const std::string &path, Bytes &data) {
  const int fd = open(path.c_str(), O_RDONLY);

  if (fd < 0)
    return false;

  Bytes result;
  uint8_t buffer[65536];

  for (;;) {
    const ssize_t count = read(fd, buffer, sizeof(buffer));

    if (count < 0) {
      if (errno == EINTR)
        continue;

      const int saved = errno;
      close(fd);
      errno = saved;
      return false;
    }

    if (count == 0)
      break;

    result.insert(result.end(), buffer, buffer + count);
  }

  close(fd);
  data.swap(result);
  return true;
}

bool replaceFile(const std::string &path, const Bytes &data) {
  const std::string target = getRealPath(path);
  struct stat st;

  if (stat(target.c_str(), &st))
    return false;

  std::string pattern = target + ".cstemp.XXXXXX";
  std::vector<char> name(pattern.begin(), pattern.end());
  name.push_back('\0');
  const int fd = mkstemp(name.data());

  if (fd >= 0) {
    const bool ok = writeAll(fd, data) && !fchmod(fd, st.st_mode & 07777);
    int saved = errno;

    if (close(fd) && ok)
      saved = errno;

    if (ok && !rename(name.data(), target.c_str()))
      return true;

    unlink(name.data());
    errno = ok ? errno : saved;
    return false;
  }

  const int out = open(target.c_str(), O_WRONLY | O_TRUNC);

  if (out < 0)
    return false;

  const bool ok = writeAll(out, data);
  const int saved = errno;
  close(out);
  errno = saved;
  return ok;
}

bool writeFile(const std::string &path, const Bytes &data) {
  if (path == "-")
    return writeAll(STDOUT_FILENO, data);

  const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);

  if (fd < 0)
    return false;

  const bool ok = writeAll(fd, data);
  const int saved = errno;

  if (close(fd) && ok)
    return false;

  errno = saved;
  return ok;
}

bool isDirectory(const std::string &path) {
  struct stat st;
  return !stat(path.c_str(), &st) && S_ISDIR(st.st_mode);
}

bool isRegularFile(const std::string &path) {
  struct stat st;
  return !stat(path.c_str(), &st) && S_ISREG(st.st_mode);
}

bool isSymlink(const std::string &path) {
  struct stat st;
  return !lstat(path.c_str(), &st) && S_ISLNK(st.st_mode);
}

bool isExecutable(const std::string &path) {
  struct stat st;
  return !stat(path.c_str(), &st) && S_ISREG(st.st_mode) &&
         (st.st_mode & 0111);
}

bool pathExists(const std::string &path) {
  struct stat st;
  return !lstat(path.c_str(), &st);
}

bool readLink(const std::string &path, std::string &target) {
  std::vector<char> buffer(PATH_MAX + 1);
  const ssize_t length = readlink(path.c_str(), buffer.data(), PATH_MAX);

  if (length < 0)
    return false;

  target.assign(buffer.data(), static_cast<size_t>(length));
  return true;
}

bool listDirectory(const std::string &path, std::vector<std::string> &names) {
  DIR *dir = opendir(path.c_str());

  if (!dir)
    return false;

  std::vector<std::string> result;

  while (const dirent *entry = readdir(dir)) {
    const std::string name = entry->d_name;

    if (name != "." && name != "..")
      result.push_back(name);
  }

  closedir(dir);
  std::sort(result.begin(), result.end());
  names.swap(result);
  return true;
}

bool makeDirectory(const std::string &path) {
  return !mkdir(path.c_str(), 0755) || (errno == EEXIST && isDirectory(path));
}

std::string getRealPath(const std::string &path) {
  char *resolved = realpath(path.c_str(), nullptr);

  if (!resolved)
    return path;

  const std::string result = resolved;
  free(resolved);
  return result;
}

std::string getBaseName(const std::string &path) {
  std::string trimmed = path;

  while (trimmed.size() > 1 && trimmed.back() == '/')
    trimmed.pop_back();

  const size_t slash = trimmed.rfind('/');
  return slash == std::string::npos ? trimmed : trimmed.substr(slash + 1);
}

std::string getDirName(const std::string &path) {
  std::string trimmed = path;

  while (trimmed.size() > 1 && trimmed.back() == '/')
    trimmed.pop_back();

  const size_t slash = trimmed.rfind('/');

  if (slash == std::string::npos)
    return ".";

  return slash == 0 ? "/" : trimmed.substr(0, slash);
}

std::string joinPath(const std::string &dir, const std::string &name) {
  if (dir.empty() || dir == ".")
    return name;

  return dir.back() == '/' ? dir + name : dir + "/" + name;
}

} // namespace util
