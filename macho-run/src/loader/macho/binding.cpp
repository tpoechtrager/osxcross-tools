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

// DynLoader's fixups: rebasing a slid image and binding its imports. A Mach-O
// image describes them in one of three ways, and fix() picks the one it has:
//  - chained fixups (chained-fixups.cpp): the slots themselves form chains;
//    used by programs for current macOS versions.
//  - the opcodes of LC_DYLD_INFO (here and rebase.cpp): streams of opcodes name
//    the slots to bind and to rebase; used since macOS 10.6. Older arm64e
//    images add BIND_OPCODE_THREADED, which chains the slots too.
//  - relocations (relocations.cpp): the indirect symbol table and relocation
//    entries; used by programs for macOS 10.4 and 10.5.
#include "macho/static-pointers.h"
#include "macho/loader.h"
#include <algorithm>
#include <climits>
#include <cstdlib>
#include <functional>

uint64_t DynLoader::segAddr(Image *img, uint64_t segi, uint64_t off, int size) {
  if (segi >= img->segs.size() || off > img->segs[segi].vmsize ||
      (uint64_t)size > img->segs[segi].vmsize - off) {
    throw Fail(
        EXIT_BAD_IMAGE,
        fmt("%s: fixup at offset 0x%llx of segment %llu is outside the segment",
            img->path.c_str(), (unsigned long long)off,
            (unsigned long long)segi));
  }

  return img->segs[segi].vmaddr + img->slide + off;
}

void DynLoader::fix(Image *img) {
  signedSlots.clear(); // of an image whose fixups failed

  if (img->hasChained)
    chainedFixups(img);
  else if (img->hasInfo)
    classicFixups(img);
  else if (img->hasDysymtab)
    relocationFixups(img);

  mem.writeAuthPointers(signedSlots);
  signedSlots.clear();

  if (img->arm64e())
    signFunctionTables(mem, img->d, img->slide);
}

// Reads through a pointer into the memory of the program when there is one.
uint64_t DynLoader::rd(Image *, uint64_t addr, int n) {
  if (uint8_t *p = mem.hostPtr(addr, n, false)) {
    uint64_t v = 0;
    memcpy(&v, p, n);
    return v;
  }

  return mem.readWord(addr, n);
}

void DynLoader::wr(Image *, uint64_t addr, uint64_t v, int n) {
  if (uint8_t *p = mem.hostPtr(addr, n, true)) {
    memcpy(p, &v, n);
    return;
  }

  mem.writeWord(addr, v, n);
}

void DynLoader::undefined(Image *img, const std::vector<std::string> &missing) {
  std::string names;

  for (auto &m : missing)
    names += (names.empty() ? "" : " ") + m;

  bool many = missing.size() > 1;
  const std::string cause =
      !missingRuntime.empty()
          ? "probably because " + missingRuntime
          : std::string("the C library of macho-run does not have ") +
                (many ? "them" : "it");
  throw Fail(EXIT_BAD_IMAGE, img->path + ": undefined symbol" +
                                 (many ? "s " : " ") + names + " (" + cause +
                                 ")");
}

enum BindSymbolFlag { WEAK_IMPORT = 1, NON_WEAK_DEFINITION = 8 };

constexpr uint32_t MhWeakDefines = 0x8000;

// The binds of an opcode stream of LC_DYLD_INFO (bind, lazy bind, weak bind):
// segment index, offset in the segment, symbol, dylib ordinal, addend, symbol
// flags, type.
typedef std::function<void(uint64_t segi, uint64_t off, const std::string &name,
                           int64_t ordinal, int64_t addend, int flags, int typ)>
    BindFn;

// BIND_OPCODE_THREADED of older arm64e images: its first form gives the size of
// a table, which the binds after it fill (calls of the BindFn with a segment of
// NoSegment). The second form starts a chain of slots (Arm64eSlot) that refer
// to the table.
const uint64_t NoSegment = ~0ull;
typedef std::function<void(uint64_t segi, uint64_t off)> ThreadFn;

// The high nibble selects the operation. The low nibble carries its immediate
// operand.
enum class BindMode { REGULAR, LAZY, WEAK };
enum class BindOpcode : uint8_t {
  DONE = 0x00,
  SET_ORDINAL = 0x10,
  SET_ORDINAL_ULEB = 0x20,
  SET_SPECIAL_ORDINAL = 0x30,
  SET_SYMBOL = 0x40,
  SET_TYPE = 0x50,
  SET_ADDEND = 0x60,
  SET_SEGMENT_OFFSET = 0x70,
  ADD_ADDRESS = 0x80,
  BIND = 0x90,
  BIND_ADD_ADDRESS = 0xa0,
  BIND_ADD_SCALED = 0xb0,
  BIND_SKIPPING = 0xc0,
  THREADED = 0xd0,
};

// What the opcodes of a bind stream have set so far.
struct BindState {
  std::string name;
  int flags = 0, typ = POINTER_FIXUP;
  int64_t addend = 0, ordinal = 0;
  uint64_t segi = 0, a = 0; // the segment and the offset in it
  // the table of threaded binds
  bool table = false;
  uint64_t tableSize = 0, tableUsed = 0;
};

// BIND_OPCODE_THREADED with the immediate IMM (B: the whole byte): the size of
// the table, or a chain of slots to apply.
static void threadedBindOpcode(Image *img, uint8_t b, BindMode mode,
                               uint64_t &i, BindState &st,
                               const ThreadFn &thread) {
  const Bytes &d = img->d;
  const int imm = b & 0x0f;

  if (!img->arm64e() || mode != BindMode::REGULAR) {
    throw Fail(EXIT_BAD_IMAGE,
               img->path +
                   ": threaded binds outside the binds of an arm64e image");
  }

  // BIND_SUBOPCODE_THREADED_SET_BIND_ORDINAL_TABLE_SIZE_ULEB
  if (imm == 0 && !st.table) {
    st.tableSize = uleb(d, i);
    st.table = true;
  } else if (imm == 1 && st.table) { // BIND_SUBOPCODE_THREADED_APPLY
    thread(st.segi, st.a);
  } else {
    throw Fail(EXIT_BAD_IMAGE,
               fmt("%s: unknown bind opcode 0x%x", img->path.c_str(), b));
  }
}

// One of the BIND opcodes: calls FN for each slot that it binds, or for the
// next entry of the table of threaded binds.
static void bindOpcode(Image *img, uint8_t b, BindMode mode, uint64_t &i,
                       BindState &st, const BindFn &fn) {
  const Bytes &d = img->d;
  const uint64_t w = img->w;
  const auto op = static_cast<BindOpcode>(b & 0xf0);
  const int imm = b & 0x0f;
  uint64_t times = 1, skip = 0;

  if (st.table) {
    if (op != BindOpcode::BIND || st.tableUsed++ >= st.tableSize) {
      throw Fail(EXIT_BAD_IMAGE,
                 fmt("%s: bind opcode 0x%x does not fit the table of %llu "
                     "threaded binds",
                     img->path.c_str(), b, (unsigned long long)st.tableSize));
    }

    fn(NoSegment, 0, st.name, st.ordinal, st.addend, st.flags, POINTER_FIXUP);
    return;
  }

  if (op == BindOpcode::BIND_SKIPPING) {
    times = uleb(d, i);
    skip = uleb(d, i);
  }

  for (uint64_t t = 0; t < times; t++) {
    if (!(mode == BindMode::WEAK && (st.flags & NON_WEAK_DEFINITION))) {
      // 8: a definition of the image itself
      fn(st.segi, st.a, st.name, st.ordinal, st.addend, st.flags, st.typ);
    }

    st.a += w + skip;
  }

  if (op == BindOpcode::BIND_ADD_ADDRESS)
    st.a += uleb(d, i);
  else if (op == BindOpcode::BIND_ADD_SCALED)
    st.a += imm * w;
}

// Runs the opcode stream of SIZE bytes at file offset OFF: FN for each bind,
// THREAD for each chain of threaded binds.
static void walkBinds(Image *img, uint64_t off, uint64_t size, BindMode mode,
                      const BindFn &fn, const ThreadFn &thread) {
  const Bytes &d = img->d;
  uint64_t i = off, end = off + size;
  BindState st;

  while (i < end) {
    uint8_t b = get<uint8_t>(d, i++);
    const auto op = static_cast<BindOpcode>(b & 0xf0);
    const int imm = b & 0x0f;

    switch (op) {
    // DONE ends the entry of a lazy bind and the whole stream of the others
    case BindOpcode::DONE:
      if (mode != BindMode::LAZY)
        return;

      st.addend = 0;
      st.typ = POINTER_FIXUP;
      break;

    case BindOpcode::SET_ORDINAL:
      st.ordinal = imm;
      break;

    case BindOpcode::SET_ORDINAL_ULEB:
      st.ordinal = (int64_t)uleb(d, i);
      break;

    case BindOpcode::SET_SPECIAL_ORDINAL:
      st.ordinal = imm ? (int64_t)(imm | 0xf0) - 256 : 0;
      break;

    case BindOpcode::SET_SYMBOL:
      st.name = cstrAt(d, i);
      i += st.name.size() + 1;
      st.flags = imm;
      break;

    case BindOpcode::SET_TYPE:
      st.typ = imm;
      break;

    case BindOpcode::SET_ADDEND:
      st.addend = sleb(d, i);
      break;

    case BindOpcode::SET_SEGMENT_OFFSET:
      st.segi = imm;
      st.a = uleb(d, i);
      break;

    case BindOpcode::ADD_ADDRESS:
      st.a += uleb(d, i);
      break;

    case BindOpcode::THREADED:
      threadedBindOpcode(img, b, mode, i, st, thread);
      break;

    case BindOpcode::BIND:
    case BindOpcode::BIND_ADD_ADDRESS:
    case BindOpcode::BIND_ADD_SCALED:
    case BindOpcode::BIND_SKIPPING:
      bindOpcode(img, b, mode, i, st, fn);
      break;

    default:
      throw Fail(EXIT_BAD_IMAGE,
                 fmt("%s: unknown bind opcode 0x%x", img->path.c_str(), b));
    }
  }
}

// One chain of slots of BIND_OPCODE_THREADED, from offset OFF of segment SEGI
// on. TARGETS: the values of the table of binds, 0 for a missing weak import.
void DynLoader::threadedFixups(Image *img, uint64_t segi, uint64_t off,
                               const std::vector<uint64_t> &targets) {
  for (;;) {
    const uint64_t addr = segAddr(img, segi, off, 8);
    const Arm64eSlot slot(rd(img, addr, 8));
    uint64_t value;

    if (slot.bind()) {
      if (slot.ordinal(16) >= targets.size()) {
        throw Fail(
            EXIT_BAD_IMAGE,
            fmt("%s: threaded bind to import %llu, but there are %zu imports",
                img->path.c_str(), (unsigned long long)slot.ordinal(16),
                targets.size()));
      }

      value = targets[slot.ordinal(16)];

      if (value && !slot.auth())
        value += (uint64_t)slot.addend();
    } else {
      value = slot.target(img->base + img->slide, img->slide, false);
    }

    if (slot.auth() && value)
      signedSlots.push_back(slot.pointer(addr, value));
    else
      wr(img, addr, value, 8);

    if (!slot.next())
      return;

    off += slot.next() * 8;
  }
}

void DynLoader::classicFixups(Image *img) {
  const uint32_t *info = img->info;
  uint64_t mask = img->w == 8 ? ~0ull : 0xffffffffull;

  if (img->slide && info[1])
    rebase(img, info[0], info[1]);

  std::vector<std::string> missing;
  std::unordered_set<std::string> seenMissing;
  std::vector<uint64_t> threadTargets;

  struct BindStream {
    uint32_t off, size;
    BindMode mode;
  };

  for (BindStream m : {BindStream{info[2], info[3], BindMode::REGULAR},
                       BindStream{info[6], info[7], BindMode::LAZY},
                       BindStream{info[4], info[5], BindMode::WEAK}}) {
    if (!m.size)
      continue;

    // Only images marked MH_WEAK_DEFINES participate in weak coalescing.
    if (m.mode == BindMode::WEAK) {
      bool others = false;

      for (Image *o : images)
        if (o->flags & MhWeakDefines)
          others = true;

      if (!others)
        continue;
    }

    walkBinds(
        img, m.off, m.size, m.mode,
        [&](uint64_t segi, uint64_t o, const std::string &name, int64_t ordinal,
            int64_t addend, int flags, int typ) {
          if (m.mode == BindMode::WEAK)
            ordinal = SpecialOrdinal::WEAK_LOOKUP;

          if (typ != POINTER_FIXUP) {
            throw Fail(EXIT_BAD_IMAGE, fmt("%s: unsupported bind type %d",
                                           img->path.c_str(), typ));
          }

          uint64_t v;
          if (!lookup(img, ordinal, name, v)) {
            // A weak bind without a definition elsewhere keeps the
            // image's own pointer. A missing weak import (or an import
            // from a missing weak dylib) is 0, whatever the addend.
            if (m.mode == BindMode::WEAK)
              return;

            if (!((flags & WEAK_IMPORT) || missingDylib(img, ordinal)) &&
                seenMissing.insert(name).second) {
              missing.push_back(name);
            }

            v = 0;
            addend = 0;
          }

          uint64_t val = (v + (uint64_t)addend) & mask;

          if (segi == NoSegment) {
            threadTargets.push_back(val);
            return;
          }

          wr(img, segAddr(img, segi, o, img->w), val, img->w);
        },
        [&](uint64_t segi, uint64_t o) {
          threadedFixups(img, segi, o, threadTargets);
        });
  }

  if (!missing.empty())
    undefined(img, missing);
}
