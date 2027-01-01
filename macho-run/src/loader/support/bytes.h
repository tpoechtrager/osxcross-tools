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

#ifndef OSXCROSS_MACHO_RUN_SUPPORT_BYTES_H
#define OSXCROSS_MACHO_RUN_SUPPORT_BYTES_H

// The bytes of files and buffers and how the loader reads words from them.

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <sys/mman.h>
#include <unistd.h>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "error.h"

// A mapping of a whole file. The destructor unmaps it and closes the file.
struct FileMap {
  int fd = -1;
  void *base = MAP_FAILED;
  size_t len = 0;

  ~FileMap() {
    if (base != MAP_FAILED)
      munmap(base, len);

    if (fd >= 0)
      close(fd);
  }
};

// The bytes of a file or of a buffer. Either owned (a vector) or a read-only
// view of a file mapping (MAP_PRIVATE, shared by the copies; a slice of a fat
// file is a view with an offset). fd() and fileOff() tell where a view comes
// from. A copy of a view shares the mapping, a copy of owned bytes copies them.
// No lock: an object belongs to one thread at a time.
class Bytes {
  std::vector<uint8_t> v;
  std::shared_ptr<FileMap> m;
  const uint8_t *p = nullptr;
  size_t n = 0;

public:
  Bytes() {}

  explicit Bytes(size_t k) : v(k) {}

  Bytes(const uint8_t *a, const uint8_t *b) : v(a, b) {}

  static Bytes view(std::shared_ptr<FileMap> fm, size_t off, size_t len) {
    Bytes b;
    b.m = fm;
    b.p = (const uint8_t *)fm->base + off;
    b.n = len;
    return b;
  }

  // The LEN bytes at OFF: a view of the same mapping, or a copy of owned bytes.
  // The caller has checked the range.
  Bytes slice(size_t off, size_t len) const {
    if (!m)
      return Bytes(data() + off, data() + off + len);

    Bytes b = *this;
    b.p += off;
    b.n = len;
    return b;
  }

  // Whether this is a view of a file mapping.
  bool mapped() const { return (bool)m; }

  // The file behind a view, -1 for owned bytes. The FileMap closes it.
  int fd() const { return m ? m->fd : -1; }

  // The offset of a view in its file, 0 for owned bytes.
  size_t fileOff() const {
    return m ? (size_t)(p - (const uint8_t *)m->base) : 0;
  }

  const uint8_t *data() const { return m ? p : v.data(); }

  // Writing to a slice must leave the file mapping and sibling slices intact.
  uint8_t *mutableData() {
    own();
    return v.data();
  }

  size_t size() const { return m ? n : v.size(); }

  bool empty() const { return size() == 0; }

  const uint8_t &operator[](size_t i) const { return data()[i]; }

  const uint8_t *begin() const { return data(); }

  const uint8_t *end() const { return data() + size(); }

  // pushBack, resize, assign and insert make a view into owned bytes first.
  void pushBack(uint8_t c) {
    own();
    v.push_back(c);
  }

  void resize(size_t k, uint8_t val = 0) {
    own();
    v.resize(k, val);
  }

  void assign(const uint8_t *a, const uint8_t *b) {
    m.reset();
    v.assign(a, b);
  }

  // Appends [a, b). The first argument, a position, is not looked at.
  void insert(const uint8_t *, const uint8_t *a, const uint8_t *b) {
    own();
    v.insert(v.end(), a, b);
  }

  bool operator==(const Bytes &o) const {
    return size() == o.size() && !memcmp(data(), o.data(), size());
  }

  // Makes a view into owned bytes, so that they can change.
  void own() {
    if (m) {
      v.assign(p, p + n);
      m.reset();
    }
  }
};

// Symbol names and their addresses.
typedef std::unordered_map<std::string, uint64_t> SymMap;

// Little endian reads at OFF; a read past the end is a damaged file.
template <class T> inline T get(const Bytes &d, uint64_t off) {
  if (off > d.size() || sizeof(T) > d.size() - off)
    throw Fail(EXIT_BAD_IMAGE, "truncated Mach-O file");

  T v;
  memcpy(&v, d.data() + off, sizeof(T));
  return v;
}

// Writes v at p, which need not be aligned. No range check.
template <class T> inline void put(uint8_t *p, T v) {
  memcpy(p, &v, sizeof(T));
}

// Append the N-byte word V (4 or 8).
inline void pushWord(Bytes &b, uint64_t v, int n) {
  for (int i = 0; i < n; i++)
    b.pushBack((uint8_t)(v >> (8 * i)));
}

// A host block of SIZE bytes (anonymous, private): the pages of the file D at
// OFF..OFF+FILESIZE mapped into it (copy on write), the rest zero. Null when D
// is not a file mapping, OFF is not host page aligned or the host refuses the
// mapping. The caller unmaps it.
uint8_t *hostBlock(const Bytes &d, uint64_t off, uint64_t filesize,
                   uint64_t size);
// The NUL terminated string at 'off' of d. Throws Fail when d ends before the
// NUL.
std::string cstrAt(const Bytes &d, uint64_t off);
// The unsigned and the signed LEB128 number at offset I of D, the variable
// length numbers of the Mach-O link data. I moves past it. A number that runs
// past the end throws Fail; bits above 64 are dropped.
uint64_t uleb(const Bytes &d, uint64_t &i);
int64_t sleb(const Bytes &d, uint64_t &i);

#endif // OSXCROSS_MACHO_RUN_SUPPORT_BYTES_H
