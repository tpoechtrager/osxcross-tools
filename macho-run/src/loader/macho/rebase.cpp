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

// The rebase opcodes of LC_DYLD_INFO. See binding.cpp.
#include "loader.h"

enum class RebaseOpcode : uint8_t {
  DONE = 0x00,
  SET_TYPE = 0x10,
  SET_SEGMENT_OFFSET = 0x20,
  ADD_ADDRESS = 0x30,
  ADD_SCALED = 0x40,
  REBASE_IMMEDIATE = 0x50,
  REBASE_ULEB = 0x60,
  REBASE_ADD_ADDRESS = 0x70,
  REBASE_SKIPPING = 0x80,
};

// Slide the pointers of the rebase opcodes of LC_DYLD_INFO.
void DynLoader::rebase(Image *img, uint64_t off, uint64_t size) {
  const Bytes &d = img->d;
  uint64_t i = off, end = off + size, w = img->w, segi = 0, a = 0;
  uint64_t mask = img->w == 8 ? ~0ull : 0xffffffffull;
  int typ = POINTER_FIXUP;
  // i386 has text relocations: the stubs of a dylib load the lazy pointer with
  // an absolute address (REBASE_TYPE_TEXT_ABSOLUTE32), which is rebased like a
  // pointer.
  const int textAbsolute32 = 2;
  auto rebasePointer = [&]() {
    if (typ != POINTER_FIXUP && !(typ == textAbsolute32 && w == 4)) {
      throw Fail(EXIT_BAD_IMAGE,
                 fmt("%s: unsupported rebase type %d", img->path.c_str(), typ));
    }

    uint64_t p = segAddr(img, segi, a, (int)w);
    wr(img, p, (rd(img, p, (int)w) + img->slide) & mask, (int)w);
  };

  while (i < end) {
    uint8_t b = get<uint8_t>(d, i++);
    const auto op = static_cast<RebaseOpcode>(b & 0xf0);
    const int imm = b & 0x0f;

    if (op == RebaseOpcode::DONE)
      break;

    switch (op) {
    case RebaseOpcode::SET_TYPE:
      typ = imm;
      break;

    case RebaseOpcode::SET_SEGMENT_OFFSET:
      segi = imm;
      a = uleb(d, i);
      break;

    case RebaseOpcode::ADD_ADDRESS:
      a += uleb(d, i);
      break;

    case RebaseOpcode::ADD_SCALED:
      a += imm * w;
      break;

    case RebaseOpcode::REBASE_IMMEDIATE:
      for (int k = 0; k < imm; k++) {
        rebasePointer();
        a += w;
      }

      break;
    case RebaseOpcode::REBASE_ULEB: {
      uint64_t n = uleb(d, i);

      for (uint64_t k = 0; k < n; k++) {
        rebasePointer();
        a += w;
      }

      break;
    }

    case RebaseOpcode::REBASE_ADD_ADDRESS: {
      rebasePointer();
      a += w + uleb(d, i);
      break;
    }

    case RebaseOpcode::REBASE_SKIPPING: {
      uint64_t n = uleb(d, i), skip = uleb(d, i);

      for (uint64_t k = 0; k < n; k++) {
        rebasePointer();
        a += w + skip;
      }

      break;
    }

    default:
      throw Fail(EXIT_BAD_IMAGE,
                 fmt("%s: unknown rebase opcode 0x%x", img->path.c_str(), b));
    }
  }
}
