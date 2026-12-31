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

// The operations of FILE_OP that list a directory.
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "support/own-descriptors.h"
#include "syscalls/files/descriptors.h"
#include "syscalls/files/file-calls.h"
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

// Appends the entries of the directory FD to PACKED: u64 inode, u32 record
// length, u16 name length, u8 type, a byte of padding and the name with a NUL,
// padded to 8 bytes. The offset of FD does not change.
bool packDirectory(int fd, std::vector<uint8_t> &packed) {
  LoaderFdLimit raised;
  int d = loaderFd(openat(fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  off_t before = -1;

  // no search permission: a copy, which shares the offset
  if (d < 0 && errno == EACCES) {
    before = lseek(fd, 0, SEEK_CUR);
    d = loaderFd(fcntl(fd, F_DUPFD_CLOEXEC, 0));
  }

  DIR *dir = d < 0 ? nullptr : fdopendir(d);

  if (!dir) {
    int e = errno;

    if (d >= 0)
      close(d);

    errno = e;
    return false;
  }

  rewinddir(dir);
  // /dev/fd lists the descriptors of the program only.
  char link[64];
  ssize_t ln =
      readlink(fmt("/proc/self/fd/%d", d).c_str(), link, sizeof link - 1);
  link[ln < 0 ? 0 : ln] = 0;
  bool ownFds = link == fmt("/proc/%d/fd", (int)getpid());

  while (struct dirent *e = readdir(dir)) {
    if (ownFds && atoi(e->d_name) >= fdBase())
      continue;

    unsigned type = e->d_type;
    size_t namlen = strlen(e->d_name);

    if (type == DT_UNKNOWN) { // the file system does not say: ask
      struct stat st;

      if (fstatat(dirfd(dir), e->d_name, &st, AT_SYMLINK_NOFOLLOW) == 0) {
        // the DT_ values are the S_IFMT bits shifted
        type = (st.st_mode & S_IFMT) >> 12;
      }
    }

    size_t reclen = 16 + ((namlen + 1 + 7) & ~(size_t)7);
    uint8_t rec[16] = {0};
    uint64_t ino = e->d_ino;
    uint32_t rl = (uint32_t)reclen;
    uint16_t nl = (uint16_t)namlen;
    memcpy(rec, &ino, 8);
    memcpy(rec + 8, &rl, 4);
    memcpy(rec + 12, &nl, 2);
    rec[14] = (uint8_t)type;
    size_t at = packed.size();
    packed.resize(at + reclen, 0);
    memcpy(packed.data() + at, rec, 16);
    memcpy(packed.data() + at + 16, e->d_name, namlen);
  }

  closedir(dir);

  if (before >= 0)
    lseek(fd, before, SEEK_SET);

  return true;
}

size_t recordLength(const std::vector<uint8_t> &packed, size_t at) {
  uint32_t length;
  memcpy(&length, &packed[at + 8], 4);
  return length;
}

} // namespace

// every entry of the directory FD, packed
// (macho-runtime/libc/file/file-extra.c); the result is the size
int64_t FileCalls::listDirectory(int64_t fd, int64_t buf, int64_t count,
                                 int64_t &result) {
  Memory &m = machine.mem();
  std::vector<uint8_t> packed;

  if (!packDirectory((int)fd, packed))
    return fileError(errno);

  result = (int64_t)packed.size();

  if (count >= result && result)
    m.mustStore(buf, packed.data(), (size_t)result);

  return 0;
}

// For getattrlistbulk: the entries from the offset OFF of the packed list on
// that fit into COUNT bytes; the result is their size. The list is that of
// the first call and stays until the descriptor is closed: the positions of a
// host's directory can change when entries are removed (tmpfs of Linux before
// 6.6).
int64_t FileCalls::readDirectory(int64_t fd, int64_t buf, int64_t count,
                                 int64_t off, int64_t &result) {
  Memory &m = machine.mem();

  if (count < 0 || off < 0)
    return darwin::INVALID_ARGUMENT;

  Descriptors::Listing *listing = descriptors.listing((int)fd);

  if (!off || !listing) {
    std::vector<uint8_t> packed;

    if (!packDirectory((int)fd, packed))
      return fileError(errno);

    listing = &descriptors.addListing((int)fd);
    listing->packed.swap(packed);
    listing->last = 0;
  }

  const std::vector<uint8_t> &list = listing->packed;
  size_t from = (uint64_t)off < listing->last ? 0 : listing->last;

  // lseek of the program can point into a record
  while (from < list.size() && from < (uint64_t)off)
    from += recordLength(list, from);

  listing->last = from;
  size_t end = from;

  while (end < list.size() &&
         end + recordLength(list, end) - from <= (size_t)count) {
    end += recordLength(list, end);
  }

  if (end > from)
    m.mustStore(buf, list.data() + from, end - from);

  result = (int64_t)(end - from);

  return 0;
}

// Moves the offset of the directory FD from COUNT to OFF. The result is 0
// when another thread moved it before.
int64_t FileCalls::advanceDirectory(int64_t fd, int64_t count, int64_t off,
                                    int64_t &result) {
  result = lseek((int)fd, 0, SEEK_CUR) == (off_t)count;

  if (result && lseek((int)fd, (off_t)off, SEEK_SET) < 0)
    return fileError(errno);

  return 0;
}
