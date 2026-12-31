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

#include "macho/loader.h"
#include <algorithm>
#include <climits>
#include <cstdlib>
#include <functional>

// ---- fixups ----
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

// N bytes at ADDR (a pointer into the memory of the guest when there is one).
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

// The page_start entries of dyld_chained_starts_in_segment: a page without
// chain, a page whose entry indexes a list of starts in the same array
// (MULTIPLE_CHAINS), and the mark of the last entry of such a list.
enum ChainedPageStart {
  NO_CHAIN = 0xffff,
  MULTIPLE_CHAINS = 0x8000,
  LAST_CHAIN = 0x8000
};

enum BindSymbolFlag { WEAK_IMPORT = 1, NON_WEAK_DEFINITION = 8 };

constexpr uint32_t MhWeakDefines = 0x8000;

enum ImportFormat { PLAIN_IMPORT = 1, IMPORT_ADDEND = 2, IMPORT_ADDEND64 = 3 };

// Pointer32 is DYLD_CHAINED_PTR_32, the format of arm64_32 and other 32-bit
// images. The formats of arm64e images: see Arm64eSlot;
// POINTER_ARM64E_USERLAND and POINTER_ARM64E_USERLAND24 have offsets as
// targets, the latter binds with 24 bits.
enum PointerFormat {
  POINTER_ARM64E = 1,
  POINTER64 = 2,
  POINTER32 = 3,
  POINTER64_OFFSET = 6,
  POINTER_ARM64E_USERLAND = 9,
  POINTER_ARM64E_USERLAND24 = 12
};

void DynLoader::chainedFixups(Image *img) {
  const Bytes &d = img->d;
  uint64_t off = img->chained[0];
  const std::string &path = img->path;
  uint32_t version = get<uint32_t>(d, off),
           startsOff = get<uint32_t>(d, off + 4),
           importsOff = get<uint32_t>(d, off + 8),
           symbolsOff = get<uint32_t>(d, off + 12),
           importsCount = get<uint32_t>(d, off + 16),
           importsFormat = get<uint32_t>(d, off + 20),
           symbolsFormat = get<uint32_t>(d, off + 24);
  if (version != 0 || symbolsFormat != 0)
    throw Fail(EXIT_BAD_IMAGE, path + ": unsupported chained fixups header");

  struct Target {
    bool none;
    uint64_t v;
    int64_t addend;
  };

  std::vector<Target> targets;
  targets.reserve(importsCount);
  std::vector<std::string> missing;

  for (uint32_t i = 0; i < importsCount; i++) {
    uint64_t noff;
    int64_t ordinal, addend = 0;
    bool weak;

    if (importsFormat == PLAIN_IMPORT) {
      uint32_t v = get<uint32_t>(d, off + importsOff + 4ull * i);
      noff = v >> 9;
      ordinal = v & 0xff;
      weak = v >> 8 & 1;

      if (ordinal > 0xf0)
        ordinal -= 256;
      // dyld_chained_import_addend: the addend is an int32_t
    } else if (importsFormat == IMPORT_ADDEND) {
      uint32_t v = get<uint32_t>(d, off + importsOff + 8ull * i);
      addend = get<int32_t>(d, off + importsOff + 8ull * i + 4);
      noff = v >> 9;
      ordinal = v & 0xff;
      weak = v >> 8 & 1;

      if (ordinal > 0xf0)
        ordinal -= 256;
    } else if (importsFormat == IMPORT_ADDEND64) {
      uint64_t v = get<uint64_t>(d, off + importsOff + 16ull * i);
      addend = (int64_t)get<uint64_t>(d, off + importsOff + 16ull * i + 8);
      noff = v >> 32;
      ordinal = v & 0xffff;
      weak = v >> 16 & 1;

      if (ordinal > 0xfff0)
        ordinal -= 65536;
    } else {
      throw Fail(EXIT_BAD_IMAGE,
                 fmt("%s: unsupported chained imports format %u", path.c_str(),
                     importsFormat));
    }

    std::string name = cstrAt(d, off + symbolsOff + noff);
    uint64_t v;

    if (!lookup(img, ordinal, name, v)) {
      if (!(weak || missingDylib(img, ordinal)))
        missing.push_back(name);

      // a missing weak import is 0, whatever the addend
      targets.push_back(Target{true, 0, 0});
    } else {
      targets.push_back(Target{false, v, addend});
    }
  }

  if (!missing.empty())
    undefined(img, missing);

  uint64_t starts = off + startsOff;
  uint64_t base = img->base + img->slide;
  uint32_t segCount = get<uint32_t>(d, starts);

  for (uint32_t si = 0; si < segCount; si++) {
    uint32_t so = get<uint32_t>(d, starts + 4 + 4ull * si);

    if (!so)
      continue;

    uint16_t pageSize = get<uint16_t>(d, starts + so + 4),
             fmtp = get<uint16_t>(d, starts + so + 6),
             pageCount = get<uint16_t>(d, starts + so + 20);
    uint64_t segOff = get<uint64_t>(d, starts + so + 8);

    const bool arm64e = fmtp == POINTER_ARM64E ||
                        fmtp == POINTER_ARM64E_USERLAND ||
                        fmtp == POINTER_ARM64E_USERLAND24;

    if (!arm64e && fmtp != POINTER64 && fmtp != POINTER32 &&
        fmtp != POINTER64_OFFSET) {
      throw Fail(
          EXIT_BAD_IMAGE,
          fmt("%s: unsupported chained pointer format %u", path.c_str(), fmtp));
    }

    // The entries are 4 bytes in the 32-bit format and 8 bytes in the 64-bit
    // formats. Both link their next entry in units of 4 bytes, those of arm64e
    // in units of 8 bytes.
    uint64_t width = fmtp == POINTER32 ? 4 : 8, stride = arm64e ? 8 : 4;
    uint32_t maxValid = get<uint32_t>(d, starts + so + 16),
             startsSize = get<uint32_t>(d, starts + so);

    for (uint32_t pi = 0; pi < pageCount; pi++) {
      uint16_t ps = get<uint16_t>(d, starts + so + 22 + 2ull * pi);

      if (ps == NO_CHAIN)
        continue;

      // One chain start, or the list that the entry indexes.
      std::vector<uint16_t> chainStarts;

      if (ps & MULTIPLE_CHAINS) {
        for (uint32_t k = ps & ~MULTIPLE_CHAINS;; k++) {
          if (22 + 2ull * k + 2 > startsSize) {
            throw Fail(
                EXIT_BAD_IMAGE,
                path + ": chained fixups: the list of chain starts is cut off");
          }

          uint16_t e = get<uint16_t>(d, starts + so + 22 + 2ull * k);

          chainStarts.push_back(e & ~LAST_CHAIN);

          if (e & LAST_CHAIN)
            break;
        }
      } else {
        chainStarts.push_back(ps);
      }

      // The chain stays in its page. Reading and writing through one pointer to
      // the page saves the lookup of the memory for every entry. A page that
      // has no pointer takes the slow path (rd, wr).
      uint64_t pageAddr = base + segOff + (uint64_t)pi * pageSize;
      uint64_t pageLen = 0;

      if (si < img->segs.size() &&
          (uint64_t)pi * pageSize < img->segs[si].vmsize) {
        pageLen = std::min<uint64_t>(pageSize, img->segs[si].vmsize -
                                                   (uint64_t)pi * pageSize);
      }

      uint8_t *page = pageLen ? mem.hostPtr(pageAddr, pageLen, true) : nullptr;

      for (uint16_t cs : chainStarts) {
        uint64_t addr = pageAddr + cs;

        for (;;) {
          uint64_t rel = addr - img->slide -
                         (si < img->segs.size() ? img->segs[si].vmaddr : 0);

          if (si >= img->segs.size() || rel > img->segs[si].vmsize - width ||
              img->segs[si].vmsize < width) {
            throw Fail(EXIT_BAD_IMAGE,
                       fmt("%s: chained fixup at 0x%llx is outside segment %u",
                           path.c_str(),
                           (unsigned long long)(addr - img->slide), si));
          }

          uint64_t inPage = addr - pageAddr;

          if (inPage >= pageSize) {
            throw Fail(EXIT_BAD_IMAGE,
                       fmt("%s: a chain of fixups leaves its page at 0x%llx",
                           path.c_str(),
                           (unsigned long long)(addr - img->slide)));
          }

          uint8_t *slot = page && inPage <= pageLen && width <= pageLen - inPage
                              ? page + inPage
                              : nullptr;
          uint64_t raw = 0;

          if (slot)
            memcpy(&raw, slot, width);
          else
            raw = rd(img, addr, width);

          const Arm64eSlot slot64e(raw);
          uint64_t nxt = arm64e              ? slot64e.next()
                         : fmtp == POINTER32 ? (raw >> 26) & 0x1f
                                             : (raw >> 51) & 0xfff,
                   val;
          bool bind = arm64e              ? slot64e.bind()
                      : fmtp == POINTER32 ? raw >> 31
                                          : raw >> 63;

          if (bind) {
            uint64_t ordinal =
                         fmtp == POINTER32 ? raw & 0xfffff : raw & 0xffffff,
                     inlineAddend = fmtp == POINTER32 ? (raw >> 20) & 0x3f
                                                      : (raw >> 24) & 0xff;

            if (arm64e) {
              ordinal =
                  slot64e.ordinal(fmtp == POINTER_ARM64E_USERLAND24 ? 24 : 16);
              inlineAddend = slot64e.auth() ? 0 : (uint64_t)slot64e.addend();
            }

            if (ordinal >= targets.size()) {
              throw Fail(EXIT_BAD_IMAGE,
                         fmt("%s: chained bind to import %llu, but there are "
                             "%zu imports",
                             path.c_str(), (unsigned long long)ordinal,
                             targets.size()));
            }

            const Target &t = targets[ordinal];
            val = t.none ? 0 : t.v + (uint64_t)t.addend + inlineAddend;
          } else if (arm64e) {
            val = slot64e.target(base, img->slide, fmtp != POINTER_ARM64E);
          } else if (fmtp == POINTER32) {
            uint32_t target = raw & 0x3ffffff;

            // A target above maxValid is not an address: dyld stores target -
            // (0x04000000 + maxValid) / 2 (a small integer in a pointer slot),
            // unrelocated.
            val = target > maxValid
                      ? (uint32_t)(target - (0x04000000u + maxValid) / 2)
                      : target + img->slide;
          } else {
            uint64_t target = raw & 0xfffffffffull, high8 = (raw >> 36) & 0xff;
            val = (target + (fmtp == POINTER64_OFFSET ? base : img->slide)) |
                  (high8 << 56);
          }

          if (arm64e && slot64e.auth() && val)
            signedSlots.push_back(slot64e.pointer(addr, val));
          else if (slot)
            memcpy(slot, &val, width);
          else
            wr(img, addr, val, width);

          if (nxt == 0)
            break;

          addr += nxt * stride;
        }
      }
    }
  }
}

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

static void walkBinds(Image *img, uint64_t off, uint64_t size, BindMode mode,
                      const BindFn &fn, const ThreadFn &thread) {
  const Bytes &d = img->d;
  uint64_t i = off, end = off + size;
  uint64_t w = img->w, a = 0, segi = 0;
  std::string name;
  int flags = 0, typ = POINTER_FIXUP;
  int64_t addend = 0, ordinal = 0;
  bool table = false;
  uint64_t tableSize = 0, tableUsed = 0;

  while (i < end) {
    uint8_t b = get<uint8_t>(d, i++);
    const auto op = static_cast<BindOpcode>(b & 0xf0);
    const int imm = b & 0x0f;

    switch (op) {
    // DONE ends the entry of a lazy bind and the whole stream of the others
    case BindOpcode::DONE:
      if (mode != BindMode::LAZY)
        return;

      addend = 0;
      typ = POINTER_FIXUP;
      break;

    case BindOpcode::SET_ORDINAL:
      ordinal = imm;
      break;

    case BindOpcode::SET_ORDINAL_ULEB:
      ordinal = (int64_t)uleb(d, i);
      break;

    case BindOpcode::SET_SPECIAL_ORDINAL:
      ordinal = imm ? (int64_t)(imm | 0xf0) - 256 : 0;
      break;

    case BindOpcode::SET_SYMBOL:
      name = cstrAt(d, i);
      i += name.size() + 1;
      flags = imm;
      break;

    case BindOpcode::SET_TYPE:
      typ = imm;
      break;

    case BindOpcode::SET_ADDEND:
      addend = sleb(d, i);
      break;

    case BindOpcode::SET_SEGMENT_OFFSET:
      segi = imm;
      a = uleb(d, i);
      break;

    case BindOpcode::ADD_ADDRESS:
      a += uleb(d, i);
      break;

    case BindOpcode::THREADED:
      if (!img->arm64e() || mode != BindMode::REGULAR) {
        throw Fail(EXIT_BAD_IMAGE,
                   img->path +
                       ": threaded binds outside the binds of an arm64e image");
      }

      // BIND_SUBOPCODE_THREADED_SET_BIND_ORDINAL_TABLE_SIZE_ULEB
      if (imm == 0 && !table) {
        tableSize = uleb(d, i);
        table = true;
      } else if (imm == 1 && table) { // BIND_SUBOPCODE_THREADED_APPLY
        thread(segi, a);
      } else {
        throw Fail(EXIT_BAD_IMAGE,
                   fmt("%s: unknown bind opcode 0x%x", img->path.c_str(), b));
      }

      break;

    case BindOpcode::BIND:
    case BindOpcode::BIND_ADD_ADDRESS:
    case BindOpcode::BIND_ADD_SCALED:
    case BindOpcode::BIND_SKIPPING: {
      uint64_t times = 1, skip = 0;

      if (table) {
        if (op != BindOpcode::BIND || tableUsed++ >= tableSize) {
          throw Fail(EXIT_BAD_IMAGE,
                     fmt("%s: bind opcode 0x%x does not fit the table of %llu "
                         "threaded binds",
                         img->path.c_str(), b, (unsigned long long)tableSize));
        }

        fn(NoSegment, 0, name, ordinal, addend, flags, POINTER_FIXUP);
        break;
      }

      if (op == BindOpcode::BIND_SKIPPING) {
        times = uleb(d, i);
        skip = uleb(d, i);
      }

      for (uint64_t t = 0; t < times; t++) {
        if (!(mode == BindMode::WEAK && (flags & NON_WEAK_DEFINITION))) {
          // 8: a definition of the image itself
          fn(segi, a, name, ordinal, addend, flags, typ);
        }

        a += w + skip;
      }

      if (op == BindOpcode::BIND_ADD_ADDRESS)
        a += uleb(d, i);
      else if (op == BindOpcode::BIND_ADD_SCALED)
        a += imm * w;

      break;
    }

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

// Slide the pointers of the rebase opcodes of LC_DYLD_INFO.
