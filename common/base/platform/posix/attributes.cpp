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


#include "common/base/platform/attributes.h"

#include <algorithm>
#include <cerrno>
#include <cstring>

#include <sys/stat.h>
#include <sys/types.h>

#if defined(__APPLE__) || defined(__linux__)
#include <sys/xattr.h>
#elif defined(__FreeBSD__)
#include <sys/extattr.h>
#endif

namespace platform {

namespace {

#ifdef __linux__
const char Prefix[] = "user.";
#else
const char Prefix[] = "";
#endif

ssize_t listNames(const char *path, char *names, size_t size) {
#if defined(__APPLE__)
  return listxattr(path, names, size, XATTR_NOFOLLOW);
#elif defined(__linux__)
  return llistxattr(path, names, size);
#elif defined(__FreeBSD__)
  return extattr_list_link(path, EXTATTR_NAMESPACE_USER, names, size);
#else
  (void)path;
  (void)names;
  (void)size;
  errno = ENOTSUP;
  return -1;
#endif
}

ssize_t readValue(const char *path, const char *name, void *data,
                  size_t size) {
#if defined(__APPLE__)
  return getxattr(path, name, data, size, 0, XATTR_NOFOLLOW);
#elif defined(__linux__)
  return lgetxattr(path, name, data, size);
#elif defined(__FreeBSD__)
  return extattr_get_link(path, EXTATTR_NAMESPACE_USER, name, data, size);
#else
  (void)path;
  (void)name;
  (void)data;
  (void)size;
  errno = ENOTSUP;
  return -1;
#endif
}

bool writeValue(const char *path, const char *name, const void *data,
                size_t size) {
#if defined(__APPLE__)
  return !setxattr(path, name, data, size, 0, XATTR_NOFOLLOW);
#elif defined(__linux__)
  return !lsetxattr(path, name, data, size, 0);
#elif defined(__FreeBSD__)
  return extattr_set_link(path, EXTATTR_NAMESPACE_USER, name, data, size) ==
         static_cast<ssize_t>(size);
#else
  (void)path;
  (void)name;
  (void)data;
  (void)size;
  errno = ENOTSUP;
  return false;
#endif
}

ssize_t listNames(int fd, char *names, size_t size) {
#if defined(__APPLE__)
  return flistxattr(fd, names, size, 0);
#elif defined(__linux__)
  return flistxattr(fd, names, size);
#elif defined(__FreeBSD__)
  return extattr_list_fd(fd, EXTATTR_NAMESPACE_USER, names, size);
#else
  (void)fd;
  (void)names;
  (void)size;
  errno = ENOTSUP;
  return -1;
#endif
}

ssize_t readValue(int fd, const char *name, void *data, size_t size) {
#if defined(__APPLE__)
  return fgetxattr(fd, name, data, size, 0, 0);
#elif defined(__linux__)
  return fgetxattr(fd, name, data, size);
#elif defined(__FreeBSD__)
  return extattr_get_fd(fd, EXTATTR_NAMESPACE_USER, name, data, size);
#else
  (void)fd;
  (void)name;
  (void)data;
  (void)size;
  errno = ENOTSUP;
  return -1;
#endif
}

bool writeValue(int fd, const char *name, const void *data, size_t size) {
#if defined(__APPLE__)
  return !fsetxattr(fd, name, data, size, 0, 0);
#elif defined(__linux__)
  return !fsetxattr(fd, name, data, size, 0);
#elif defined(__FreeBSD__)
  return extattr_set_fd(fd, EXTATTR_NAMESPACE_USER, name, data, size) ==
         static_cast<ssize_t>(size);
#else
  (void)fd;
  (void)name;
  (void)data;
  (void)size;
  errno = ENOTSUP;
  return false;
#endif
}

// The names that listNames() reported, without the prefix, sorted. 'list' is
// a path or a descriptor.
template <class Target>
bool collectNames(Target list, std::vector<std::string> &names) {
  names.clear();
  const ssize_t size = listNames(list, nullptr, 0);

  if (size <= 0)
    return size == 0;

  std::vector<char> buffer(static_cast<size_t>(size));
  const ssize_t length = listNames(list, buffer.data(), buffer.size());

  if (length < 0)
    return false;

  const size_t end = static_cast<size_t>(length);

  for (size_t pos = 0; pos < end;) {
#ifdef __FreeBSD__
    // A byte with the length before each name, and no NUL after it.
    const size_t count = static_cast<unsigned char>(buffer[pos++]);

    if (count > end - pos)
      break;

    names.push_back(std::string(buffer.data() + pos, count));
    pos += count;
#else
    const std::string name(buffer.data() + pos,
                           strnlen(buffer.data() + pos, end - pos));
    pos += name.size() + 1;

    // Linux also lists the attributes of the system, such as the ACL.
    if (name.compare(0, sizeof(Prefix) - 1, Prefix) == 0)
      names.push_back(name.substr(sizeof(Prefix) - 1));
#endif
  }

  std::sort(names.begin(), names.end());
  return true;
}

template <class Target>
bool collectValue(Target target, const std::string &name,
                  std::vector<uint8_t> &data, uint64_t limit) {
  const std::string stored = Prefix + name;
  ssize_t size = readValue(target, stored.c_str(), nullptr, 0);

  if (size < 0)
    return false;

  if (static_cast<uint64_t>(size) > limit) {
    errno = EFBIG;
    return false;
  }

  data.resize(static_cast<size_t>(size));

  // Without a buffer, only the size would be read again.
  if (size > 0)
    size = readValue(target, stored.c_str(), data.data(), data.size());

  if (size < 0)
    return false;

  data.resize(static_cast<size_t>(size));
  return true;
}

} // unnamed namespace

bool listAttributes(const std::string &path, std::vector<std::string> &names) {
  return collectNames(path.c_str(), names);
}

bool readEntryAttribute(const std::string &path, const std::string &name,
                        std::vector<uint8_t> &data, uint64_t limit) {
  return collectValue(path.c_str(), name, data, limit);
}

bool writeEntryAttribute(const std::string &path, const std::string &name,
                         const std::vector<uint8_t> &data) {
  const std::string stored = Prefix + name;

  if (writeValue(path.c_str(), stored.c_str(), data.data(), data.size()))
    return true;

  const int saved = errno;
  struct stat info;

  if ((saved != EACCES && saved != EPERM) || lstat(path.c_str(), &info) != 0 ||
      S_ISLNK(info.st_mode) || (info.st_mode & S_IWUSR) != 0 ||
      chmod(path.c_str(), (info.st_mode & 07777) | S_IWUSR) != 0) {
    errno = saved;
    return false;
  }

  const bool written =
      writeValue(path.c_str(), stored.c_str(), data.data(), data.size());
  const int error = errno;
  chmod(path.c_str(), info.st_mode & 07777);
  errno = error;
  return written;
}

bool listHandleAttributes(intptr_t handle, std::vector<std::string> &names) {
  return collectNames(static_cast<int>(handle), names);
}

bool readHandleAttribute(intptr_t handle, const std::string &name,
                         std::vector<uint8_t> &data, uint64_t limit) {
  return collectValue(static_cast<int>(handle), name, data, limit);
}

bool writeHandleAttribute(intptr_t handle, const std::string &name,
                          const std::vector<uint8_t> &data) {
  const std::string stored = Prefix + name;
  const int fd = static_cast<int>(handle);

  if (writeValue(fd, stored.c_str(), data.data(), data.size()))
    return true;

  // As for writeEntryAttribute(): a file that its owner cannot write.
  const int saved = errno;
  struct stat info;

  if ((saved != EACCES && saved != EPERM) || fstat(fd, &info) != 0 ||
      (info.st_mode & S_IWUSR) != 0 ||
      fchmod(fd, (info.st_mode & 07777) | S_IWUSR) != 0) {
    errno = saved;
    return false;
  }

  const bool written =
      writeValue(fd, stored.c_str(), data.data(), data.size());
  const int error = errno;
  fchmod(fd, info.st_mode & 07777);
  errno = error;
  return written;
}

} // namespace platform
