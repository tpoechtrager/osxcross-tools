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

#include "core/machine.h"
#include "syscalls/blocking.h"
#include "syscalls/files/descriptors.h"
#include "syscalls/memory/address-space.h"
#include <algorithm>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <unistd.h>
#include <vector>

// The program is about to cut the file ST to SIZE bytes.
void AddressSpace::beforeCut(const struct stat &st, uint64_t size) {
  for (auto it = privateMaps.begin(); it != privateMaps.end();) {
    if (it->second.ino == st.st_ino && it->second.dev == st.st_dev &&
        size < (uint64_t)st.st_size) {
      machine.mem().keepContents(it->first, it->second.end - it->first);
      it = privateMaps.erase(it);
    } else {
      ++it;
    }
  }
}

// The program is about to open the file ST for writing. Larger mappings follow
// the file, see mapPrivate.
void AddressSpace::beforeWriting(const struct stat &st) {
  for (auto it = privateMaps.begin(); it != privateMaps.end();) {
    if (it->second.ino == st.st_ino && it->second.dev == st.st_dev &&
        it->second.end - it->first <= KeptMax) {
      machine.mem().keepContents(it->first, it->second.end - it->first);
      it = privateMaps.erase(it);
    } else {
      ++it;
    }
  }
}

// Whether the program can write to the file ST now. With many descriptors, it
// does not look at them all.
bool AddressSpace::mayWrite(const struct stat &st) const {
  const size_t lookMax = 100;

  if (descriptors.opened().size() > lookMax)
    return true;

  for (const auto &f : fileMaps)
    if (f.second.writable)
      return true;

  auto writes = [&](int fd) {
    struct stat other;
    int mode = fcntl(fd, F_GETFL);
    return mode >= 0 && (mode & O_ACCMODE) != O_RDONLY &&
           fstat(fd, &other) == 0 && other.st_ino == st.st_ino &&
           other.st_dev == st.st_dev;
  };

  return writes(0) || writes(1) || writes(2) ||
         std::any_of(descriptors.opened().begin(), descriptors.opened().end(),
                     writes);
}

// pread for a copy of a file. UNLOCK: what is not in the page cache is read
// without the lock of the loader, so that the other threads do not wait for the
// disk.
ssize_t AddressSpace::readForCopy(int fd, uint8_t *buf, size_t n, uint64_t off,
                                  bool unlock) {
#if defined(__linux__) && defined(RWF_NOWAIT)
  if (unlock) {
    iovec v = {buf, n};
    const ssize_t k = preadv2(fd, &v, 1, (off_t)off, RWF_NOWAIT);

    if (k == (ssize_t)n)
      return k;
  }
#endif
  auto call = [&] { return pread(fd, buf, n, (off_t)off); };
  return unlock ? unlocked(machine, call) : call();
}

// mmap(MAP_PRIVATE) of the file FD (ST) with FILEBYTES bytes from OFF on.
// RESERVED: no other thread gets the range.
bool AddressSpace::mapPrivate(uint64_t addr, uint64_t size, int prot, int fd,
                              uint64_t off, uint64_t filebytes,
                              const struct stat &st, bool reserved) {
  // On macOS, changes of the file after the mmap do not show. That needs a copy
  // of the file. A small file gets it now, one up to KeptMax when the program
  // opens the file for writing. Copying them all at once would be slow for a
  // linker, which maps thousands of object files.
  const uint64_t copyMax = 16 << 10;
  Memory &m = machine.mem();
  const bool follow = filebytes > KeptMax ||
                      (filebytes > copyMax && !(prot & MEM_W) && !mayWrite(st));

  // Not for code: the file system may be mounted with noexec.
  if (follow && !(prot & MEM_X) &&
      m.mapPrivateFile(addr, size, prot, fd, off)) {
    privateMaps[addr] = {addr + size, st.st_dev, st.st_ino};
    return true;
  }

  // The pages behind the end of the file fault until it grows.
  uint64_t copied = roundup(filebytes, machine.arch().page);
  const bool behind =
      copied < size && !(prot & MEM_X) &&
      m.mapPrivateFile(addr + copied, size - copied, prot, fd, off + copied);

  if (!behind)
    copied = size;

  const uint64_t chunk = 1 << 20;
  std::vector<uint8_t> buf((size_t)std::min(filebytes, chunk));
  ssize_t k = readForCopy(fd, buf.data(), buf.size(), off, reserved);
  bool ok = !copied || m.mapCopy(addr, copied, prot, buf.data(),
                                 (size_t)std::max<ssize_t>(k, 0));

  for (uint64_t done = 0; ok && k > 0 && (done += (uint64_t)k) < filebytes;) {
    k = pread(fd, buf.data(), (size_t)std::min(filebytes - done, chunk),
              (off_t)(off + done));
    // the file got shorter: zeros
    ok = k <= 0 || m.write(addr + done, buf.data(), (size_t)k);
  }

  if (!ok) {
    if (behind)
      m.unmap(addr + copied, size - copied);

    m.unmap(addr, copied);
  }

  return ok;
}
