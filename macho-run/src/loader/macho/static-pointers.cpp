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

// The chains of __thread_starts and the function tables of arm64e images. See
// macho/static-pointers.h.
#include "macho/file.h"
#include "macho/format.h"
#include "macho/static-pointers.h"

static bool isThreadStarts(const SegInfo &seg, const Section &s) {
  return seg.name == "__TEXT" && s.name == "__thread_starts";
}

bool hasStaticPointers(const Bytes &d) {
  for (auto &seg : machoSegments(d)) {
    for (auto &s : seg.secs)
      if (isThreadStarts(seg, s))
        return true;
  }

  return false;
}

void fixStaticPointers(Memory &mem, const Bytes &d, const std::string &path) {
  if (!imageIsArm64e(d))
    return;

  uint64_t machHeader = 0, next = 0; // NEXT: behind the last slot
  const auto segments = machoSegments(d);
  auto bad = [&](const char *what, uint64_t v) {
    return Fail(EXIT_BAD_IMAGE, fmt("%s: __thread_starts: %s 0x%llx",
                                    path.c_str(), what, (unsigned long long)v));
  };
  auto inSegment = [&](uint64_t addr) {
    for (auto &seg : segments) {
      if (seg.name != "__PAGEZERO" && seg.vmsize >= 8 && addr >= seg.vmaddr &&
          addr - seg.vmaddr <= seg.vmsize - 8) {
        return true;
      }
    }

    return false;
  };

  for (auto &seg : segments)
    if (seg.name == "__TEXT")
      machHeader = seg.vmaddr;

  std::vector<AuthPointer> pointers;

  for (auto &seg : segments) {
    for (auto &s : seg.secs) {
      if (!isThreadStarts(seg, s))
        continue;

      if (s.size < 4 || s.size % 4 || s.addr < seg.vmaddr ||
          s.addr - seg.vmaddr > seg.vmsize ||
          s.size > seg.vmsize - (s.addr - seg.vmaddr)) {
        throw bad("section of size", s.size);
      }

      // A word of flags (1: the stride is 8 bytes, else 4), then the offsets of
      // the first slots from the mach header, in ascending order.
      const uint64_t flags = mem.readWord(s.addr, 4),
                     stride = flags & 1 ? 8 : 4;

      if (flags > 1)
        throw bad("unknown flags", flags);

      for (uint64_t o = 4; o + 4 <= s.size; o += 4) {
        const uint64_t start = mem.readWord(s.addr + o, 4);

        if (start == 0xffffffff)
          break;

        for (uint64_t addr = machHeader + start;;) {
          if (addr < next || !inSegment(addr)) {
            throw bad(addr < next ? "overlapping chains at"
                                  : "a chain leaves the segments at",
                      addr);
          }

          next = addr + 8;
          const Arm64eSlot slot(mem.readWord(addr, 8));

          if (slot.bind())
            throw bad("a bind at", addr);

          const uint64_t value = slot.target(machHeader, 0, false);

          if (slot.auth())
            pointers.push_back(slot.pointer(addr, value));
          else
            mem.writeWord(addr, value, 8);

          if (!slot.next())
            break;

          addr += slot.next() * stride;
        }
      }
    }
  }

  mem.writeAuthPointers(pointers);
  signFunctionTables(mem, d, 0);
}

void signFunctionTables(Memory &mem, const Bytes &d, uint64_t slide) {
  std::vector<AuthPointer> functions;

  if (!mem.checksPointers())
    return;

  for (auto &seg : machoSegments(d)) {
    for (auto &s : seg.secs) {
      const uint64_t step = s.type == S_THREAD_LOCAL_VARIABLES ? 24
                            : s.type == S_MOD_INIT_FUNC_POINTERS ||
                                    s.type == S_MOD_TERM_FUNC_POINTERS
                                ? 8
                                : 0;

      for (uint64_t o = 0; step && o + step <= s.size; o += step) {
        const uint64_t addr = s.addr + slide + o,
                       function = mem.stripPointer(mem.readWord(addr, 8));

        if (function)
          functions.push_back({addr, function, 0, false, 0});
      }
    }
  }

  mem.writeAuthPointers(functions);
}
