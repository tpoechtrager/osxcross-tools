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

// fork of a native program: the copies of its memory that the child gets.

#ifdef __linux__
#include "native.h"
#include <algorithm>
#include <cerrno>
#include <sys/sendfile.h>
#include <system_error>
#include <thread>
#include <unistd.h>

namespace native {
// The data that exists in SIZE bytes of FD from OFF on, as calls of FN(offset,
// size).
template <class F>
static void forData(int fd, uint64_t off, uint64_t size, F fn) {
  for (uint64_t at = off, end = off + size; at < end;) {
    off_t s = lseek(fd, (off_t)at, SEEK_DATA);

    if (s < 0 || (uint64_t)s >= end)
      return; // ENXIO: only a hole is left

    off_t e = lseek(fd, s, SEEK_HOLE);

    at = e < 0 ? end : std::min(end, (uint64_t)e);
    fn((uint64_t)s, at - (uint64_t)s);
  }
}

static int copyRange(int to, const uint64_t at, int from, uint64_t off,
                     uint64_t size) {
  if (lseek(to, (off_t)at, SEEK_SET) < 0)
    return errno;

  off_t in = (off_t)off;

  while (size) {
    ssize_t n =
        sendfile(to, from, &in, (size_t)std::min<uint64_t>(size, 1u << 30));

    if (n < 0 && errno == EINTR)
      continue;

    if (n <= 0)
      return n < 0 ? errno : EIO;

    size -= (uint64_t)n;
  }

  return 0;
}

// How many memfds copyMemory uses, and with TOTAL the bytes that it copies.
uint64_t NativeCpu::copyTargets(uint64_t &total) const {
  const uint64_t perThread = 8ull << 20;
  total = 0;

  for (auto &kv : regions) {
    const Region &r = kv.second;

    if (r.mem && !r.shared) {
      forData(r.mem->fd, r.off, r.end - r.start,
              [&](uint64_t, uint64_t n) { total += n; });
    }
  }

  const uint64_t cpus =
      real ? std::max(1u, std::thread::hardware_concurrency()) : 1;
  return std::max<uint64_t>(1,
                            std::min({cpus, total / perThread, (uint64_t)4}));
}

// Which parts of the memory go where in the targets of F, about SHARE bytes of
// data each.
void NativeCpu::planCopies(ForkMemory &f, uint64_t share) const {
  uint64_t filled = 0; // of the last target
  const Region *before = nullptr;
  f.targets.resize(1);

  // Neighbours in one memfd stay neighbours, so that the kernel lists them as
  // before (region()). Others get a gap.
  auto place = [&](uint64_t start, uint64_t size, bool adjacent) {
    ForkMemory::Target &t = f.targets.back();

    if (!adjacent) {
      t.used += t.used ? PageSize : 0;
      t.used += hugeGap(start, size, t.used);
    }

    f.parts.push_back({start, start + size, t.used, f.targets.size() - 1});
    t.used += size;
  };

  for (auto &kv : regions) {
    const Region &r = kv.second;

    if (!r.mem || r.shared) {
      before = nullptr;
      continue;
    }

    uint64_t done = 0; // of the region: has a place
    bool adjacent = before && before->end == r.start && before->mem == r.mem &&
                    before->off + (before->end - before->start) == r.off;

    forData(r.mem->fd, r.off, r.end - r.start,
            [&](uint64_t off, uint64_t size) {
              uint64_t at = off - r.off;

              while (size) {
                if (filled >=
                    share) { // the rest of the region goes to the next target
                  if (at > done) {
                    place(r.start + done, at - done, adjacent);
                    done = at;
                  }

                  f.targets.emplace_back();
                  adjacent = false;
                  filled = 0;
                }

                uint64_t k = std::min(size, share - filled);
                k = std::min(size, (k + PageSize - 1) & ~(PageSize - 1));
                // Its offset in the target follows when the part has its place:
                // the address of the program until then.
                f.targets.back().ranges.push_back(
                    {r.mem->fd, r.off + at, r.start + at, k});
                filled += k;
                at += k;
                size -= k;
              }
            });

    place(r.start + done, r.end - r.start - done, adjacent);
    before = &r;
  }
}

// The memfds of the targets of F, and the offsets of the ranges in them.
// Returns an errno.
int NativeCpu::allocateTargets(ForkMemory &f) {
  for (size_t i = 0; i < f.targets.size(); i++) {
    ForkMemory::Target &t = f.targets[i];
    t.mem = newBacking(std::max(t.used, (uint64_t)PageSize),
                       i + 1 == f.targets.size() ? ArenaSize : 0);

    if (!t.mem)
      return errno == EMFILE || errno == ENFILE ? EAGAIN : ENOMEM;

    t.mem->used = t.used + PageSize;
    auto part = f.parts.begin();

    for (auto &r : t.ranges) { // both are in the order of the addresses
      while (part->end <= r.to)
        ++part;

      r.to = part->off + (r.to - part->start);
    }
  }

  return 0;
}

// Copies the ranges, one thread for each target. Returns an errno.
int NativeCpu::writeCopies(ForkMemory &f) {
  FileSizeLimit raised;
  auto copy = [](ForkMemory::Target *t) {
    for (auto &r : t->ranges)
      if (!t->error)
        t->error = copyRange(t->mem->fd, r.to, r.fd, r.from, r.size);
  };
  std::vector<std::thread> threads;

  for (size_t i = 1; i < f.targets.size(); i++) {
    try {
      threads.emplace_back(copy, &f.targets[i]);
    } catch (std::system_error &) {
      copy(&f.targets[i]);
    }
  }

  copy(&f.targets[0]);

  for (auto &t : threads)
    t.join();

  for (auto &t : f.targets)
    if (t.error)
      return ENOMEM;

  return 0;
}

// Copies the memory of the program that the child gets a copy of: not the pages
// of files and shared mappings. Large memory goes to several memfds, one thread
// each: writes to one memfd exclude each other in the kernel. Returns an errno.
int NativeCpu::copyMemory(ForkMemory &f) {
  uint64_t total;
  const uint64_t n = copyTargets(total);
  planCopies(f, total / n + 1);
  const int error = allocateTargets(f);
  return error ? error : writeCopies(f);
}

// The child maps the copies of the memory over the mappings of the parent.
void NativeCpu::takeCopies(ForkMemory &f) {
  for (auto &p : f.parts) {
    split(p.start);
    split(p.end);

    for (auto it = regions.find(p.start);
         it != regions.end() && it->first < p.end; ++it) {
      Region &r = it->second;
      r.mem = f.targets[p.target].mem;
      r.off = p.off + (r.start - p.start);

      if (r.lazy) // still the file, in both new processes
        continue;

      if (!mapLocal(r)) {
        throw Fail(EXIT_INTERNAL,
                   "cannot map the memory of the program after a fork");
      }

      pushMap(r);
    }
  }

  arenas.assign(1, f.targets.back().mem);
  nextArena = 0;
}
} // namespace native
#endif
