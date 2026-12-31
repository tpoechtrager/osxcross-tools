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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_IOV_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_IOV_H

#include "../core/machine.h"
#include "core/host-wait.h"

#include <climits>
#include <memory>
#include <sys/uio.h>
#include <utility>
#include <vector>

// The array of struct iovec of the program, as the vectors of one host call.
// One call for all vectors keeps a datagram and an appended record in one
// piece, and a read returns when it has data.
class HostIov {
public:
  // Darwin's UIO_MAXIOV.
  enum : uint64_t { MAX_COUNT = 1024 };

  // WRITE: the host call fills the memory. False: COUNT or a length is out of
  // range (EINVAL, FAULT false) or the program has no such memory (EFAULT).
  bool load(Machine &machine, uint64_t addr, uint64_t count, bool write) {
    Memory &m = machine.mem();
    const unsigned ws = machine.arch().ws;
    fault = false;

    if (count > MAX_COUNT) // also a negative one
      return false;

    std::vector<std::pair<uint64_t, uint64_t>> entries;
    uint64_t sum = 0;

    for (uint64_t i = 0; i < count; i++) {
      uint8_t e[16];

      if (!m.read(addr + i * 2 * ws, e, 2 * ws)) {
        fault = true;
        return false;
      }

      uint64_t base = 0, len = 0;
      memcpy(&base, e, ws);
      memcpy(&len, e + ws, ws);

      // All lengths are checked before any memory, as on Darwin.
      if (len > INT_MAX || (sum += len) > INT_MAX)
        return false;

      entries.push_back({base, len});
    }

    for (auto &e : entries)
      if (!add(m, e.first, e.second, write))
        return false;

    return true;
  }

  // One more vector of LEN bytes at BASE, which may be zero. False: EFAULT, the
  // program has no such memory.
  bool add(Memory &m, uint64_t base, uint64_t len, bool write) {
    size += len;

    if (!len)
      return true;

    buffers.emplace_back(new HostBuffer(m, base, (size_t)len, write));

    if (!buffers.back()->valid()) {
      fault = true;
      return false;
    }

    vectors.push_back({buffers.back()->data(), (size_t)len});
    return true;
  }

  // The host call has filled the first N bytes. False: EFAULT.
  bool filled(size_t n) {
    for (size_t i = 0; i < vectors.size() && n; i++) {
      size_t k = n < vectors[i].iov_len ? n : vectors[i].iov_len;

      if (!buffers[i]->filled(k))
        return false;

      n -= k;
    }

    return true;
  }

  // The vectors behind the first DONE bytes.
  std::vector<iovec> rest(size_t done) const {
    std::vector<iovec> r;

    for (const iovec &v : vectors) {
      if (done >= v.iov_len) {
        done -= v.iov_len;
      } else {
        r.push_back({(char *)v.iov_base + done, v.iov_len - done});
        done = 0;
      }
    }

    return r;
  }

  iovec *data() { return vectors.data(); }

  int count() const { return (int)vectors.size(); }

  uint64_t total() const { return size; }

  bool fault = false;

private:
  std::vector<std::unique_ptr<HostBuffer>> buffers;
  std::vector<iovec> vectors;
  uint64_t size = 0;
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_IOV_H
