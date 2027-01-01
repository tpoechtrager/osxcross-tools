/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

// The extended attributes of the host for the C library
// (macho-runtime/include/mrun-extras.h).
#include "../../../macho-runtime/include/mrun-extras.h"
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "syscalls/files/descriptors.h"
#include "syscalls/files/extended-attributes.h"
#ifdef __linux__
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <linux/limits.h>
#include <string>
#include <vector>
#include <sys/xattr.h>
#include <unistd.h>

namespace {

constexpr uint64_t XattrNoFollow = 1, XattrCreate = 2, XattrReplace = 4;

int64_t fail() {
  if (errno == ENODATA)
    return -darwin::NO_ATTRIBUTE;

  return -fileError(errno);
}

// The names of the program live in the "user." namespace of the host, whatever
// they are.
const char *const UserPrefix = "user.";

int64_t doGet(const std::string &path, int fd, const std::string &name,
              void *buf, size_t size, bool nofollow) {
  std::string n = UserPrefix + name;
  ssize_t r = fd >= 0    ? fgetxattr(fd, n.c_str(), buf, size)
              : nofollow ? lgetxattr(path.c_str(), n.c_str(), buf, size)
                         : getxattr(path.c_str(), n.c_str(), buf, size);
  return r < 0 ? fail() : r;
}

int64_t doSet(const std::string &path, int fd, const std::string &name,
              const void *buf, size_t size, uint64_t flags) {
  std::string n = UserPrefix + name;
  int hostFlags = flags & XattrCreate    ? XATTR_CREATE
                  : flags & XattrReplace ? XATTR_REPLACE
                                         : 0;
  int r = fd >= 0 ? fsetxattr(fd, n.c_str(), buf, size, hostFlags)
          : flags & XattrNoFollow
              ? lsetxattr(path.c_str(), n.c_str(), buf, size, hostFlags)
              : setxattr(path.c_str(), n.c_str(), buf, size, hostFlags);
  return r < 0 ? fail() : 0;
}

int64_t doRemove(const std::string &path, int fd, const std::string &name,
                 bool nofollow) {
  std::string n = UserPrefix + name;
  int r = fd >= 0    ? fremovexattr(fd, n.c_str())
          : nofollow ? lremovexattr(path.c_str(), n.c_str())
                     : removexattr(path.c_str(), n.c_str());
  return r < 0 ? fail() : 0;
}

// The names in the namespace "user." without the prefix, each with its NUL.
int64_t doList(const std::string &path, int fd, std::vector<char> &out,
               bool nofollow) {
  std::vector<char> all(65536);
  ssize_t r = fd >= 0    ? flistxattr(fd, all.data(), all.size())
              : nofollow ? llistxattr(path.c_str(), all.data(), all.size())
                         : listxattr(path.c_str(), all.data(), all.size());

  if (r < 0)
    return fail();

  const size_t prefix = strlen(UserPrefix);

  for (ssize_t i = 0; i < r;) {
    const char *name = all.data() + i;
    size_t len = strlen(name) + 1;

    if (!strncmp(name, UserPrefix, prefix) && len > prefix + 1)
      out.insert(out.end(), name + prefix, name + len);

    i += (ssize_t)len;
  }

  return 0;
}

int64_t getAttribute(Machine &machine, const std::string &path, int fd,
                     const std::string &attr, const uint64_t *a) {
  Memory &m = machine.mem();
  // No value is longer than the host's limit, whatever buffer the program has.
  // The limit is applied before the size is narrowed to size_t.
  const size_t size = (size_t)std::min<uint64_t>(a[3], XATTR_SIZE_MAX);
  std::vector<char> buf(a[2] ? size : 0);
  bool nofollow = a[4] & XattrNoFollow;

  int64_t r = doGet(path, fd, attr, buf.empty() ? nullptr : buf.data(),
                    buf.size(), nofollow);

  // With a buffer of size 0, Linux returns the size as without one.
  if (r > 0 && a[2] && buf.empty())
    r = -darwin::OUT_OF_RANGE;
  else if (r > 0 && a[2] && !m.store(a[2], buf.data(), (size_t)r))
    r = -darwin::BAD_ADDRESS;

  return r;
}

int64_t setAttribute(Machine &machine, const std::string &path, int fd,
                     const std::string &attr, const uint64_t *a) {
  Memory &m = machine.mem();

  // The host refuses a longer value before it looks at the buffer.
  if (a[3] > XATTR_SIZE_MAX)
    return doSet(path, fd, attr, nullptr, XATTR_SIZE_MAX + 1, a[4]);

  std::vector<char> buf((size_t)a[3]);

  if (a[3] && (!a[2] || !m.read(a[2], buf.data(), buf.size())))
    return -darwin::BAD_ADDRESS;

  return doSet(path, fd, attr, buf.data(), buf.size(), a[4]);
}

int64_t listAttributes(Machine &machine, const std::string &path, int fd,
                       const uint64_t *a) {
  Memory &m = machine.mem();
  std::vector<char> names;

  int64_t r = doList(path, fd, names, a[3] & XattrNoFollow);

  if (r < 0)
    return r;

  if (!a[1] || a[2] == 0)
    return (int64_t)names.size();

  if (names.size() > a[2])
    return -darwin::OUT_OF_RANGE;

  return m.store(a[1], names.data(), names.size()) ? (int64_t)names.size()
                                                   : -darwin::BAD_ADDRESS;
}

} // namespace

int64_t xattrCall(Machine &machine, Descriptors &descriptors, uint64_t op,
                  const uint64_t *a) {
  Memory &m = machine.mem();
  std::string path, attr;
  // Reads the program's name: false when it is missing or too long for a name
  // of the host (ERANGE of Darwin).
  auto name = [&](uint64_t addr, std::string &out) {
    out = m.cstring(addr);
    return !out.empty() && out.size() < 128; // XATTR_MAXNAMELEN is 127
  };
  int fd = (int)(int64_t)a[op == EXTRAS_REMOVEXATTR ? 3
                           : op == EXTRAS_LISTXATTR ? 4
                                                    : 5];

  if (fd >= 0 && descriptors.belongsToLoader(fd))
    return -darwin::BAD_DESCRIPTOR;

  if (fd < 0 && (a[0] == 0 || (path = m.path(a[0])).empty()))
    return -darwin::BAD_ADDRESS;

  if (op != EXTRAS_LISTXATTR) {
    if (!a[1] || !name(a[1], attr))
      return attr.empty() ? -darwin::INVALID_ARGUMENT : -darwin::NAME_TOO_LONG;
  }

  switch (op) {
  case EXTRAS_GETXATTR:
    return getAttribute(machine, path, fd, attr, a);

  case EXTRAS_SETXATTR:
    return setAttribute(machine, path, fd, attr, a);

  case EXTRAS_REMOVEXATTR:
    return doRemove(path, fd, attr, a[2] & XattrNoFollow);

  default:
    return listAttributes(machine, path, fd, a);
  }
}
#endif
