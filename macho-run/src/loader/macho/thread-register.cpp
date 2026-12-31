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

// The thread register of arm64 programs. Darwin keeps the address of the
// thread-specific data in TPIDRRO_EL0, and programs read it inline: Go for its
// goroutine, allocators for a thread number. Only a kernel can write that
// register, and Linux leaves it 0. The C library has the address in TPIDR_EL0
// (macho-runtime/libc/thread/pthread-stubs.c), so the reads of TPIDRRO_EL0 in
// the code of an image become reads of TPIDR_EL0, which differ in one bit.
#include "cpu/memory.h"
#include "macho/loader.h"
#include <cstring>

namespace {
const uint32_t ReadTpidrroEl0 = 0xd53bd060, ReadTpidrEl0 = 0xd53bd040,
               TargetRegister = 0x1f;
} // namespace

void DynLoader::redirectThreadRegister(Image *img) {
  for (const SegInfo &seg : machoSegments(img->d)) {
    const SegCmd *cmd = nullptr;

    for (const SegCmd &s : img->segs)
      if (s.name == seg.name && s.vmaddr == seg.vmaddr)
        cmd = &s;

    for (const Section &sec : seg.secs) {
      if (!sec.code || !cmd || sec.addr < seg.vmaddr ||
          sec.addr - seg.vmaddr > cmd->filesize ||
          sec.size > cmd->filesize - (sec.addr - seg.vmaddr)) {
        continue;
      }

      const uint8_t *code =
          img->d.data() + cmd->fileoff + (sec.addr - seg.vmaddr);
      const size_t words = (size_t)sec.size / 4;

      // Blocks without a match take one test: a text section can have 100 MB.
      for (size_t block = 0; block < words; block += 256) {
        const size_t n = std::min<size_t>(256, words - block);
        uint32_t w[256], hit = 0;

        memcpy(w, code + 4 * block, 4 * n);

        for (size_t i = 0; i < n; i++)
          hit |= (w[i] & ~TargetRegister) == ReadTpidrroEl0;

        for (size_t i = 0; hit && i < n; i++) {
          if ((w[i] & ~TargetRegister) == ReadTpidrroEl0) {
            mem.writeWord(sec.addr + img->slide + 4 * (block + i),
                          ReadTpidrEl0 | (w[i] & TargetRegister), 4);
          }
        }
      }
    }
  }
}
