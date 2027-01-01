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

// The load commands of an image that dyld would load, and its exports from the
// export trie or the symbol table. See macho/image.h.
#include "image.h"

Image::Image(const std::string &p, Bytes data, bool is64Bit)
    : path(p), d(std::move(data)), wide(is64Bit) {
  if (d.size() < 32)
    throw Fail(EXIT_BAD_IMAGE, path + ": too short for a Mach-O file");

  w = wide ? 8 : 4;
  uint32_t magic = get<uint32_t>(d, 0), rawSubtype = get<uint32_t>(d, 8);
  cpu = get<uint32_t>(d, 4);
  ftype = get<uint32_t>(d, 12);
  flags = get<uint32_t>(d, 24);
  sub = rawSubtype & 0xffffff;

  if (magic != (wide ? MhMagic64 : MhMagic)) {
    throw Fail(EXIT_BAD_IMAGE,
               path + ": not a Mach-O file of this architecture");
  }

  thumb = cpu == CpuTypeArm;
  bool haveBase = false;
  LoadCommands commands(d, wide ? 32 : 28);
  uint32_t cmd;
  uint64_t o;

  while (commands.next(cmd, o)) {
    if (cmd == (wide ? LC_SEGMENT_64 : LC_SEGMENT)) {
      haveBase |= addSegment(o);
    } else if (cmd == LC_MAIN) {
      entryoff = get<uint64_t>(d, o + 8);
      hasEntryoff = true;
    } else if (cmd == LC_UNIXTHREAD) {
      // programs for iOS before 6.0 start in crt1.o of the SDK; the loader
      // starts main itself
      unixthread = true;
      // x86_THREAD_STATE64
      if (get<uint32_t>(d, 4) == CpuTypeX64 && get<uint32_t>(d, o + 8) == 4) {
        // rip
        threadEntry = get<uint64_t>(d, o + 16 + 8 * 16);
      }
    } else if (cmd == LC_LOAD_DYLIB || cmd == LC_LOAD_WEAK_DYLIB ||
               cmd == LC_REEXPORT_DYLIB || cmd == LC_LOAD_UPWARD_DYLIB ||
               cmd == LC_ID_DYLIB) {
      addDylib(cmd, o);
    } else if (cmd == LC_RPATH) {
      rpaths.push_back(cstrAt(d, o + get<uint32_t>(d, o + 8)));
    } else if (!readLinkInfo(cmd, o) && !isDylibHarmlessCmd(cmd) &&
               cmd != LC_LOAD_DYLINKER) {
      throw unsupportedCmd(path, cmd);
    }
  }

  if (!haveBase)
    throw Fail(EXIT_BAD_IMAGE, path + ": no __TEXT segment");
}

bool Image::addSegment(uint64_t o) {
  SegCmd s;

  if (o + 24 > d.size())
    throw Fail(EXIT_BAD_IMAGE, "truncated Mach-O file");

  s.name = std::string((const char *)d.data() + o + 8,
                       strnlen((const char *)d.data() + o + 8, 16));
  if (wide) {
    s.vmaddr = get<uint64_t>(d, o + 24);
    s.vmsize = get<uint64_t>(d, o + 32);
    s.fileoff = get<uint64_t>(d, o + 40);
    s.filesize = get<uint64_t>(d, o + 48);
    s.initprot = get<int32_t>(d, o + 60);
  } else {
    s.vmaddr = get<uint32_t>(d, o + 24);
    s.vmsize = get<uint32_t>(d, o + 28);
    s.fileoff = get<uint32_t>(d, o + 32);
    s.filesize = get<uint32_t>(d, o + 36);
    s.initprot = get<uint32_t>(d, o + 44);
  }

  segs.push_back(s);

  if (s.name != "__TEXT")
    return false;

  base = s.vmaddr;
  return true;
}

void Image::addDylib(uint32_t cmd, uint64_t o) {
  uint32_t nameoff = get<uint32_t>(d, o + 8);
  std::string name = cstrAt(d, o + nameoff);

  if (cmd == LC_ID_DYLIB) {
    install = name;
  } else {
    deps.push_back(Dep{name, cmd == LC_LOAD_DYLIB        ? DEP_LOAD
                             : cmd == LC_LOAD_WEAK_DYLIB ? DEP_WEAK
                             : cmd == LC_REEXPORT_DYLIB  ? DEP_REEXPORT
                                                         : DEP_UPWARD});
  }
}

bool Image::readLinkInfo(uint32_t cmd, uint64_t o) {
  switch (cmd) {
  case LC_DYLD_INFO:
  case LC_DYLD_INFO_ONLY:
    for (int k = 0; k < 10; k++)
      info[k] = get<uint32_t>(d, o + 8 + 4 * k);

    hasInfo = true;
    trie[0] = info[8];
    trie[1] = info[9];
    return true;

  case LC_DYLD_EXPORTS_TRIE:
    trie[0] = get<uint32_t>(d, o + 8);
    trie[1] = get<uint32_t>(d, o + 12);
    return true;

  case LC_DYLD_CHAINED_FIXUPS:
    chained[0] = get<uint32_t>(d, o + 8);
    chained[1] = get<uint32_t>(d, o + 12);
    hasChained = true;
    return true;

  case LC_SYMTAB:
    for (int k = 0; k < 4; k++)
      symtab[k] = get<uint32_t>(d, o + 8 + 4 * k);

    hasSymtab = true;
    return true;

  case LC_DYSYMTAB:
    for (int k = 0; k < 18; k++)
      dysymtab[k] = get<uint32_t>(d, o + 8 + 4 * k);

    hasDysymtab = true;
    return true;
  }

  return false;
}

// One node of the export trie at NODE, NAME matched up to POS. The edges of a
// trie need not be disjoint (two children may start with the same letters), so
// every matching edge is tried.
bool Image::trieFind(uint64_t node, size_t pos, const std::string &name,
                     uint64_t &addr, bool &weak, int depth,
                     Reexport *reexport) {
  uint64_t lo = trie[0], hi = (uint64_t)trie[0] + trie[1];

  if (depth > 4096 || node >= hi)
    return false;

  uint64_t i = node;
  uint64_t tsize = uleb(d, i);

  if (pos == name.size() && tsize) {
    uint64_t j = i;
    uint64_t flags = uleb(d, j);

    // EXPORT_SYMBOL_FLAGS_REEXPORT: dylib ordinal, then the name there
    if (flags & 0x08) {
      if (reexport) {
        reexport->found = true;
        reexport->ordinal = uleb(d, j);
        reexport->name = cstrAt(d, j);
        weak = false;
        return true;
      }
    } else if (!(flags & 0x10)) { // not a stub with a resolver
      // EXPORT_SYMBOL_KIND_ABSOLUTE (2): the value is not an offset in the
      // image.
      addr = (flags & 3) == 2 ? uleb(d, j) : base + uleb(d, j) + slide;
      weak = (flags & 4) != 0;
      return true;
    }
  }

  if (i >= hi || tsize >= hi - i)
    return false;

  i += tsize;
  unsigned nchildren = get<uint8_t>(d, i++);

  const auto *data = d.data();
  const auto *cursor = data + i;
  const auto *end = data + hi;

  for (unsigned c = 0; c < nchildren; c++) {
    size_t matched = pos;
    while (cursor < end && *cursor && matched < name.size() &&
           *cursor == static_cast<uint8_t>(name[matched])) {
      ++cursor;
      ++matched;
    }

    bool matches = cursor < end && !*cursor;
    while (cursor < end && *cursor)
      ++cursor;

    if (cursor == end)
      throw Fail(EXIT_BAD_IMAGE, path + ": unterminated export trie edge");
    ++cursor;

    // Most siblings don't match. Skip their variable-length offsets without
    // decoding them on every symbol lookup.
    uint64_t offset = cursor - data;
    do {
      if (cursor == end)
        throw Fail(EXIT_BAD_IMAGE, path + ": truncated export trie offset");
    } while (*cursor++ & 0x80);

    if (!matches)
      continue;

    uint64_t child = uleb(d, offset);
    if (child < hi - lo &&
        trieFind(lo + child, matched, name, addr, weak, depth + 1, reexport)) {
      return true;
    }
  }

  return false;
}

bool Image::findExport(const std::string &name, uint64_t &addr, bool &weak,
                       Reexport *reexport) {
  if ((uint64_t)trie[0] + trie[1] > d.size())
    throw Fail(EXIT_BAD_IMAGE, path + ": the export trie exceeds the file");

  // the map: 32-bit ARM, no trie, or built already
  if (thumb || !trie[1] || haveExports) {
    const SymMap &ex = exports();
    auto it = ex.find(name);

    if (it == ex.end()) {
      // The symbol table has no entry for a re-exported symbol: only the trie
      // names it.
      uint64_t a;
      bool w;
      Reexport rx;

      if (reexport && trie[1] && trieFind(trie[0], 0, name, a, w, 0, &rx) &&
          rx.found) {
        *reexport = rx;
        weak = false;
        return true;
      }

      return false;
    }

    addr = it->second;
    weak = isWeakDef(name);
    return true;
  }

  return trieFind(trie[0], 0, name, addr, weak, 0, reexport);
}

const SymMap &Image::exports() {
  if (haveExports)
    return exportList;

  haveExports = true;
  if (hasSymtab) {
    uint32_t symoff = symtab[0], nsyms = symtab[1], stroff = symtab[2];
    uint64_t step = wide ? 16 : 12;
    exportList.reserve(nsyms / 2 + 16);

    for (uint32_t i = 0; i < nsyms; i++) {
      uint64_t s = symoff + step * i;

      if (get<uint8_t>(d, s + 4) != 0x0f)
        continue; // N_SECT and N_EXT, not N_PEXT and not a debugging symbol

      uint32_t strx = get<uint32_t>(d, s);
      uint16_t desc = get<uint16_t>(d, s + 6);
      uint64_t value = wide ? get<uint64_t>(d, s + 8) : get<uint32_t>(d, s + 8);
      std::string name = cstrAt(d, stroff + (uint64_t)strx);
      exportList[name] = (value + slide) | ((thumb && (desc & 8)) ? 1 : 0);

      if (desc & 0x80)
        weakDefs.insert(name); // N_WEAK_DEF
    }
  }

  return exportList;
}

uint64_t Image::segEnd() const {
  uint64_t e = 0;

  for (auto &s : segs)
    if (s.name != "__PAGEZERO" && s.vmsize)
      e = std::max(e, s.vmaddr + s.vmsize);

  return e;
}
