/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Extended attributes: the host's attributes of the namespace "user."
   (src/loader/syscalls/files/extended-attributes.cpp), under the names that the program gives. A host file system
   without them reports ENOTSUP, as does a file that cannot take them. */
#include <errno.h>
#include <stdint.h>
#include <sys/types.h>
#include <sys/xattr.h>
#include <mrun-extras.h>

static long xattr_call(int op, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
  uint64_t block[8] = {a0, a1, a2, a3, a4, a5, 0, 0};
  long r = mrun_extras(op, block);

  if (r < 0) {
    errno = (int)-r;
    return -1;
  }

  return r;
}

#define P(x) ((uint64_t)(uintptr_t)(x))

/* position is for the resource fork, which has no attributes here. */
static int bad_position(uint32_t position) {
  if (position) {
    errno = EINVAL;
    return 1;
  }

  return 0;
}

/* Unknown option bits are ignored, as on macOS. */
static int bad_set(uint32_t position, int options) {
  if (position || ((options & XATTR_CREATE) && (options & XATTR_REPLACE))) {
    errno = EINVAL;
    return 1;
  }

  return 0;
}

ssize_t getxattr(const char* path, const char* name, void* value, size_t size, u_int32_t position, int options) {
  if (bad_position(position))
    return -1;
  return xattr_call(EXTRAS_GETXATTR, P(path), P(name), P(value), size, (uint64_t)options, (uint64_t)-1);
}

ssize_t fgetxattr(int fd, const char* name, void* value, size_t size, u_int32_t position, int options) {
  if (bad_position(position))
    return -1;
  return xattr_call(EXTRAS_GETXATTR, 0, P(name), P(value), size, (uint64_t)options, (uint64_t)(int64_t)fd);
}

int setxattr(const char* path, const char* name, const void* value, size_t size, u_int32_t position, int options) {
  if (bad_set(position, options))
    return -1;

  return (int)xattr_call(EXTRAS_SETXATTR, P(path), P(name), P(value), size, (uint64_t)options, (uint64_t)-1);
}

int fsetxattr(int fd, const char* name, const void* value, size_t size, u_int32_t position, int options) {
  if (bad_set(position, options))
    return -1;

  return (int)xattr_call(EXTRAS_SETXATTR, 0, P(name), P(value), size, (uint64_t)options, (uint64_t)(int64_t)fd);
}

int removexattr(const char* path, const char* name, int options) {
  return (int)xattr_call(EXTRAS_REMOVEXATTR, P(path), P(name), (uint64_t)options, (uint64_t)-1, 0, 0);
}

int fremovexattr(int fd, const char* name, int options) {
  return (int)xattr_call(EXTRAS_REMOVEXATTR, 0, P(name), (uint64_t)options, (uint64_t)(int64_t)fd, 0, 0);
}

ssize_t listxattr(const char* path, char* namebuff, size_t size, int options) {
  return xattr_call(EXTRAS_LISTXATTR, P(path), P(namebuff), size, (uint64_t)options, (uint64_t)-1, 0);
}

ssize_t flistxattr(int fd, char* namebuff, size_t size, int options) {
  return xattr_call(EXTRAS_LISTXATTR, 0, P(namebuff), size, (uint64_t)options, (uint64_t)(int64_t)fd, 0);
}
