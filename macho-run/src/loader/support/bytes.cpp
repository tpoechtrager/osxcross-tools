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

#include "bytes.h"
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>

// The parts of bytes.h that are not inline: mapping a part of a file into a
// block of its own, strings and LEB128 numbers.

uint8_t *hostBlock(const Bytes &d, uint64_t off, uint64_t filesize,
                   uint64_t size) {
  if (!d.mapped() || filesize > size || off + filesize > d.size())
    return nullptr;

  uint64_t foff = d.fileOff() + off;
  const uint64_t page = (uint64_t)sysconf(_SC_PAGESIZE);

  if (foff % page)
    return nullptr;

  void *p = mmap(nullptr, size, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (p == MAP_FAILED)
    return nullptr;

  // a mapping of a part of a host page would show the file behind FILESIZE
  uint64_t fp = filesize & ~(page - 1);
  if (fp && mmap(p, fp, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, d.fd(),
                 foff) == MAP_FAILED) {
    munmap(p, size);
    return nullptr;
  }

  memcpy((uint8_t *)p + fp, d.data() + off + fp,
         filesize - fp); // the last partial page: the zeros after it stay
  return (uint8_t *)p;
}

std::string cstrAt(const Bytes &d, uint64_t off) {
  if (off > d.size())
    throw Fail(EXIT_BAD_IMAGE, "truncated Mach-O file");

  const void *z = memchr(d.data() + off, 0, d.size() - off);
  if (!z)
    throw Fail(EXIT_BAD_IMAGE, "truncated Mach-O file");

  return std::string((const char *)d.data() + off, (const char *)z);
}

uint64_t uleb(const Bytes &d, uint64_t &i) {
  uint64_t v = 0;
  int s = 0;

  for (;;) {
    uint8_t b = get<uint8_t>(d, i++);

    if (s < 64)
      v |= (uint64_t)(b & 0x7f) << s;

    s += 7;
    if (!(b & 0x80))
      return v;
  }
}

int64_t sleb(const Bytes &d, uint64_t &i) {
  int64_t v = 0;
  int s = 0;

  for (;;) {
    uint8_t b = get<uint8_t>(d, i++);

    if (s < 64)
      v |= (int64_t)((uint64_t)(b & 0x7f) << s);

    s += 7;
    if (!(b & 0x80)) {
      if ((b & 0x40) && s < 64)
        v |= -((int64_t)1 << s);

      return v;
    }
  }
}
