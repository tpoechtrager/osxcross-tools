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

// The fixups of an image without LC_DYLD_INFO, as ld64 writes them for macOS
// before 10.6: the indirect symbol table binds the symbol pointers and stubs,
// external relocations bind data, and local relocations rebase an image that
// does not load at its own address (dyld's ImageLoaderMachOClassic).
#include "macho/loader.h"
#include <set>

namespace {

enum SectionTypeFlags : uint32_t {
  SECTION_TYPE_MASK = 0xff,
  NON_LAZY_SYMBOL_POINTERS = 0x6,
  LAZY_SYMBOL_POINTERS = 0x7,
  SYMBOL_STUBS = 0x8,
  // the jump table of __IMPORT: 5 byte jmp instructions
  SELF_MODIFYING_CODE = 0x04000000,
};

enum IndirectSymbol : uint32_t {
  INDIRECT_LOCAL = 0x80000000,
  INDIRECT_ABSOLUTE = 0x40000000
};

enum RelocType {
  GENERIC_VANILLA = 0,
  GENERIC_PAIR = 1,
  GENERIC_SECT_DIFF = 2,
  GENERIC_LOCAL_SECT_DIFF = 4
};

constexpr uint32_t MhTwolevel = 0x80;
constexpr uint32_t RelocScattered = 0x80000000;
constexpr int NWeakRef = 0x40;

// A section header. reserved1: the first entry of the section in the indirect
// symbol table; reserved2: the size of a stub.
struct ClassicSection {
  uint64_t addr, size;
  uint32_t flags, reserved1, reserved2;
};

std::vector<ClassicSection> classicSections(const Image *img) {
  const Bytes &d = img->d;
  LoadCommands commands(d, img->wide ? 32 : 28);
  std::vector<ClassicSection> out;
  uint32_t cmd;
  uint64_t o;

  while (commands.next(cmd, o)) {
    if (cmd != (img->wide ? LC_SEGMENT_64 : LC_SEGMENT))
      continue;

    uint32_t nsects = get<uint32_t>(d, o + (img->wide ? 64 : 48));
    uint64_t s = o + (img->wide ? 72 : 56);

    for (uint32_t k = 0; k < nsects; k++, s += img->wide ? 80 : 68) {
      ClassicSection c;

      if (img->wide) {
        c.addr = get<uint64_t>(d, s + 32);
        c.size = get<uint64_t>(d, s + 40);
        c.flags = get<uint32_t>(d, s + 64);
        c.reserved1 = get<uint32_t>(d, s + 68);
        c.reserved2 = get<uint32_t>(d, s + 72);
      } else {
        c.addr = get<uint32_t>(d, s + 32);
        c.size = get<uint32_t>(d, s + 36);
        c.flags = get<uint32_t>(d, s + 56);
        c.reserved1 = get<uint32_t>(d, s + 60);
        c.reserved2 = get<uint32_t>(d, s + 64);
      }

      out.push_back(c);
    }
  }

  return out;
}

} // namespace

// The address of the undefined symbol SYM of the symbol table; false when it
// is missing, which MISSING records unless the symbol is weak.
bool DynLoader::classicSymbol(Image *img, uint32_t sym, uint64_t &out,
                              std::vector<std::string> &missing) {
  const Bytes &d = img->d;
  const uint64_t nlistSize = img->wide ? 16 : 12;

  if (!img->hasSymtab || sym >= img->symtab[1]) {
    throw Fail(EXIT_BAD_IMAGE,
               fmt("%s: symbol index %u out of range", img->path.c_str(), sym));
  }

  uint64_t n = img->symtab[0] + (uint64_t)sym * nlistSize;
  std::string name = cstrAt(d, img->symtab[2] + get<uint32_t>(d, n));
  uint16_t desc = get<uint16_t>(d, n + 6);
  int64_t ordinal = (desc >> 8) & 0xff;

  // DYNAMIC_LOOKUP_ORDINAL
  if (!(img->flags & MhTwolevel) || ordinal == 0xfe)
    ordinal = SpecialOrdinal::FLAT_LOOKUP;
  else if (ordinal == 0xff) // EXECUTABLE_ORDINAL
    ordinal = SpecialOrdinal::MAIN_EXECUTABLE;

  if (lookup(img, ordinal, name, out))
    return true;

  out = 0;

  if (!(desc & NWeakRef) && !missingDylib(img, ordinal))
    missing.push_back(name);

  return false;
}

std::set<uint64_t> DynLoader::localRelocations(Image *img, uint64_t base) {
  const Bytes &d = img->d;
  const uint32_t *dy = img->dysymtab;
  const uint64_t w = img->w, mask = w == 8 ? ~0ull : 0xffffffffull;
  std::set<uint64_t> rebased;

  for (uint32_t k = 0; img->slide && k < dy[17]; k++) {
    uint64_t r = dy[16] + 8 * (uint64_t)k;
    uint32_t a = get<uint32_t>(d, r), info = get<uint32_t>(d, r + 4);
    uint32_t addr, typ, len;

    if (a & RelocScattered) {
      addr = a & 0xffffff;
      typ = a >> 24 & 15;
      len = a >> 28 & 3;
    } else {
      addr = a;
      typ = info >> 28;
      len = info >> 25 & 3;
    }

    // The differences of two addresses in the image (and their second halves)
    // do not change.
    if (typ == GENERIC_PAIR || typ == GENERIC_SECT_DIFF ||
        typ == GENERIC_LOCAL_SECT_DIFF) {
      continue;
    }

    if (typ != GENERIC_VANILLA || (1u << len) != w) {
      throw Fail(EXIT_BAD_IMAGE,
                 fmt("%s: unsupported local relocation 0x%08x 0x%08x",
                     img->path.c_str(), a, info));
    }

    wr(img, base + addr, (rd(img, base + addr, (int)w) + img->slide) & mask,
       (int)w);
    rebased.insert(base + addr);
  }

  return rebased;
}

// The symbol pointers and the jump table: one entry of the indirect symbol
// table each. REBASED: what localRelocations has moved already.
void DynLoader::indirectSymbols(Image *img, const std::set<uint64_t> &rebased,
                                std::vector<std::string> &missing) {
  const Bytes &d = img->d;
  const uint32_t *dy = img->dysymtab;
  const uint64_t w = img->w, mask = w == 8 ? ~0ull : 0xffffffffull;

  for (const ClassicSection &s : classicSections(img)) {
    uint32_t type = s.flags & SECTION_TYPE_MASK;
    bool jumps = type == SYMBOL_STUBS && (s.flags & SELF_MODIFYING_CODE);

    if (type != NON_LAZY_SYMBOL_POINTERS && type != LAZY_SYMBOL_POINTERS &&
        !jumps)
      continue;

    uint64_t step = jumps ? s.reserved2 : w;

    if (jumps && step != 5) {
      throw Fail(EXIT_BAD_IMAGE, fmt("%s: jump table with entries of %u bytes",
                                     img->path.c_str(), s.reserved2));
    }

    for (uint64_t k = 0; k < s.size / step; k++) {
      uint64_t idx = (uint64_t)s.reserved1 + k;

      if (idx >= dy[13]) {
        throw Fail(EXIT_BAD_IMAGE,
                   img->path + ": indirect symbol table too short");
      }

      uint32_t sym = get<uint32_t>(d, dy[12] + 4 * idx);
      uint64_t at = s.addr + k * step + img->slide, v;

      if (sym & INDIRECT_ABSOLUTE)
        continue;

      if (sym & INDIRECT_LOCAL) {
        if (!jumps && img->slide && !rebased.count(at))
          wr(img, at, (rd(img, at, (int)w) + img->slide) & mask, (int)w);

        continue;
      }

      classicSymbol(img, sym, v, missing);

      if (jumps) { // jmp rel32
        uint8_t j[5] = {0xe9};
        uint32_t rel = (uint32_t)(v - (at + 5));
        memcpy(j + 1, &rel, 4);
        mem.mustWrite(at, j, 5);
      } else {
        wr(img, at, v & mask, (int)w);
      }
    }
  }
}

// External relocations: a symbol plus the addend in place.
void DynLoader::externalRelocations(Image *img, uint64_t base,
                                    std::vector<std::string> &missing) {
  const Bytes &d = img->d;
  const uint32_t *dy = img->dysymtab;
  const uint64_t w = img->w, mask = w == 8 ? ~0ull : 0xffffffffull;

  for (uint32_t k = 0; k < dy[15]; k++) {
    uint64_t r = dy[14] + 8 * (uint64_t)k;
    uint32_t addr = get<uint32_t>(d, r), info = get<uint32_t>(d, r + 4);
    uint32_t sym = info & 0xffffff, len = info >> 25 & 3, ext = info >> 27 & 1,
             typ = info >> 28;

    if ((addr & RelocScattered) || !ext || typ != GENERIC_VANILLA ||
        (info >> 24 & 1) || (1u << len) != w) {
      throw Fail(EXIT_BAD_IMAGE,
                 fmt("%s: unsupported external relocation 0x%08x 0x%08x",
                     img->path.c_str(), addr, info));
    }

    uint64_t v;
    classicSymbol(img, sym, v, missing);
    wr(img, base + addr, (rd(img, base + addr, (int)w) + v) & mask, (int)w);
  }
}

void DynLoader::relocationFixups(Image *img) {
  std::vector<std::string> missing;

  // dyld's relocation base: the first segment, or on x86_64 the first writable
  // one.
  uint64_t base = 0;

  for (const SegCmd &s : img->segs) {
    if (img->cpu == CpuTypeX64 ? (s.initprot & 2) != 0 : true) {
      base = s.vmaddr + img->slide;
      break;
    }
  }

  // Local relocations first, as dyld does: pointers into the image itself,
  // which the binds below may replace. A local symbol pointer of the indirect
  // symbol table is rebased there unless one of them covers it.
  const std::set<uint64_t> rebased = localRelocations(img, base);
  indirectSymbols(img, rebased, missing);
  externalRelocations(img, base, missing);

  if (!missing.empty())
    undefined(img, missing);
}
