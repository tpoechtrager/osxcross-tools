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

// Load commands, segments, sections and symbol tables of a thin file. See
// macho/format.h.
#include "macho/format.h"

static std::string lcName(uint32_t cmd) {
  static const std::unordered_map<uint32_t, const char *> Names = {
      {LC_SEGMENT, "LC_SEGMENT"},
      {LC_SYMTAB, "LC_SYMTAB"},
      {LC_THREAD, "LC_THREAD"},
      {LC_UNIXTHREAD, "LC_UNIXTHREAD"},
      {LC_DYSYMTAB, "LC_DYSYMTAB"},
      {LC_LOAD_DYLIB, "LC_LOAD_DYLIB"},
      {LC_ID_DYLIB, "LC_ID_DYLIB"},
      {LC_LOAD_DYLINKER, "LC_LOAD_DYLINKER"},
      {LC_SEGMENT_64, "LC_SEGMENT_64"},
      {LC_UUID, "LC_UUID"},
      {LC_CODE_SIGNATURE, "LC_CODE_SIGNATURE"},
      {LC_SEGMENT_SPLIT_INFO, "LC_SEGMENT_SPLIT_INFO"},
      {LC_ENCRYPTION_INFO, "LC_ENCRYPTION_INFO"},
      {LC_DYLD_INFO, "LC_DYLD_INFO"},
      {LC_VERSION_MIN_MACOSX, "LC_VERSION_MIN_MACOSX"},
      {LC_VERSION_MIN_IPHONEOS, "LC_VERSION_MIN_IPHONEOS"},
      {LC_FUNCTION_STARTS, "LC_FUNCTION_STARTS"},
      {LC_DYLD_ENVIRONMENT, "LC_DYLD_ENVIRONMENT"},
      {LC_DATA_IN_CODE, "LC_DATA_IN_CODE"},
      {LC_SOURCE_VERSION, "LC_SOURCE_VERSION"},
      {LC_DYLIB_CODE_SIGN_DRS, "LC_DYLIB_CODE_SIGN_DRS"},
      {LC_ENCRYPTION_INFO_64, "LC_ENCRYPTION_INFO_64"},
      {LC_LINKER_OPTION, "LC_LINKER_OPTION"},
      {LC_LINKER_OPTIMIZATION_HINT, "LC_LINKER_OPTIMIZATION_HINT"},
      {LC_VERSION_MIN_TVOS, "LC_VERSION_MIN_TVOS"},
      {LC_VERSION_MIN_WATCHOS, "LC_VERSION_MIN_WATCHOS"},
      {LC_NOTE, "LC_NOTE"},
      {LC_BUILD_VERSION, "LC_BUILD_VERSION"},
      {LC_LOAD_WEAK_DYLIB, "LC_LOAD_WEAK_DYLIB"},
      {LC_RPATH, "LC_RPATH"},
      {LC_REEXPORT_DYLIB, "LC_REEXPORT_DYLIB"},
      {LC_DYLD_INFO_ONLY, "LC_DYLD_INFO_ONLY"},
      {LC_LOAD_UPWARD_DYLIB, "LC_LOAD_UPWARD_DYLIB"},
      {LC_MAIN, "LC_MAIN"},
      {LC_DYLD_EXPORTS_TRIE, "LC_DYLD_EXPORTS_TRIE"},
      {LC_DYLD_CHAINED_FIXUPS, "LC_DYLD_CHAINED_FIXUPS"}};
  auto it = Names.find(cmd);
  return it != Names.end() ? it->second : fmt("0x%x", cmd);
}

Fail unsupportedCmd(const std::string &path, uint32_t cmd) {
  return Fail(EXIT_BAD_IMAGE,
              path + ": load command " + lcName(cmd) + " is not supported");
}

bool isHarmlessCmd(uint32_t c) {
  switch (c) {
  case LC_SYMTAB:
  case LC_DYSYMTAB:
  case LC_UUID:
  case LC_VERSION_MIN_MACOSX:
  case LC_VERSION_MIN_IPHONEOS:
  case LC_VERSION_MIN_WATCHOS:
  case LC_FUNCTION_STARTS:
  case LC_DATA_IN_CODE:
  case LC_SOURCE_VERSION:
  case LC_BUILD_VERSION:
  case LC_ENCRYPTION_INFO_64:
  case LC_ENCRYPTION_INFO:
  case LC_RPATH:
  case LC_CODE_SIGNATURE:
    return true;
  }

  return false;
}

bool isDylibHarmlessCmd(uint32_t c) {
  if (isHarmlessCmd(c))
    return true;

  switch (c) {
  case LC_ID_DYLIB:
  case LC_DYLD_EXPORTS_TRIE:
  case LC_SEGMENT_SPLIT_INFO:
  case LC_DYLIB_CODE_SIGN_DRS:
  case LC_LINKER_OPTIMIZATION_HINT:
  case LC_VERSION_MIN_TVOS:
  case LC_NOTE:
  case LC_SUB_CLIENT:
  case LC_SUB_FRAMEWORK:
  case LC_SUB_UMBRELLA:
  case LC_SUB_LIBRARY:
    return true;
  }

  return false;
}

std::string name16(const Bytes &d, uint64_t o) {
  if (o + 16 > d.size())
    throw Fail(EXIT_BAD_IMAGE, "truncated Mach-O file");

  return std::string((const char *)d.data() + o,
                     strnlen((const char *)d.data() + o, 16));
}

// S_ATTR_PURE_INSTRUCTIONS and S_ATTR_SOME_INSTRUCTIONS.
static const uint32_t SectionInstructions = 0x80000400;

std::vector<SegInfo> machoSegments(const Bytes &d) {
  bool a32 = get<uint32_t>(d, 0) == MhMagic;

  LoadCommands commands(d, a32 ? 28 : 32);
  uint32_t cmd;
  uint64_t o;
  std::vector<SegInfo> out;

  while (commands.next(cmd, o)) {
    if (cmd == LC_SEGMENT || cmd == LC_SEGMENT_64) {
      SegInfo s;
      s.name = name16(d, o + 8);
      uint64_t first, ssize;
      uint32_t nsects;

      if (a32) {
        s.vmaddr = get<uint32_t>(d, o + 24);
        s.vmsize = get<uint32_t>(d, o + 28);
        first = o + 56;
        nsects = get<uint32_t>(d, o + 48);
        ssize = 68;
      } else {
        s.vmaddr = get<uint64_t>(d, o + 24);
        s.vmsize = get<uint64_t>(d, o + 32);
        first = o + 72;
        nsects = get<uint32_t>(d, o + 64);
        ssize = 80;
      }

      for (uint32_t k = 0; k < nsects; k++) {
        uint64_t sp = first + ssize * k;
        Section sec;
        sec.name = name16(d, sp);

        if (a32) {
          sec.addr = get<uint32_t>(d, sp + 32);
          sec.size = get<uint32_t>(d, sp + 36);
          sec.align = get<uint32_t>(d, sp + 44);
          sec.type = get<uint32_t>(d, sp + 56) & 0xff;
          sec.code = get<uint32_t>(d, sp + 56) & SectionInstructions;
        } else {
          sec.addr = get<uint64_t>(d, sp + 32);
          sec.size = get<uint64_t>(d, sp + 40);
          sec.align = get<uint32_t>(d, sp + 52);
          sec.type = get<uint32_t>(d, sp + 64) & 0xff;
          sec.code = get<uint32_t>(d, sp + 64) & SectionInstructions;
        }

        s.secs.push_back(sec);
      }

      out.push_back(s);
    }
  }

  return out;
}

static SymMap symbolsOf(const Bytes &d, bool wide, bool thumb) {

  LoadCommands commands(d, wide ? 32 : 28);
  uint32_t cmd;
  uint64_t o;
  SymMap out;

  while (commands.next(cmd, o)) {
    if (cmd == LC_SYMTAB) {
      uint32_t symoff = get<uint32_t>(d, o + 8),
               nsyms = get<uint32_t>(d, o + 12),
               stroff = get<uint32_t>(d, o + 16);
      out.reserve(nsyms);
      uint64_t step = wide ? 16 : 12;

      for (uint32_t k = 0; k < nsyms; k++) {
        uint64_t s = symoff + step * k;
        uint32_t strx = get<uint32_t>(d, s);
        uint8_t typ = get<uint8_t>(d, s + 4);

        if (typ != 0x0f)
          continue; // N_SECT and N_EXT, not N_PEXT and not a debugging symbol

        uint16_t desc = get<uint16_t>(d, s + 6);
        uint64_t value =
            wide ? get<uint64_t>(d, s + 8) : get<uint32_t>(d, s + 8);

        if (!wide && thumb && (desc & 8))
          value |= 1;

        out[cstrAt(d, stroff + (uint64_t)strx)] = value;
      }

      return out;
    }
  }

  return out;
}

SymMap machoSymbols(const Bytes &d) {
  if (get<uint32_t>(d, 0) == MhMagic)
    return symbolsOf(d, false, false);

  return symbolsOf(d, true, false);
}

SymMap machoSymbols32(const Bytes &d, bool thumb) {
  return symbolsOf(d, false, thumb);
}

bool tlsRange(const Bytes &d, TlsRange &r) {
  bool haveLo = false, haveVars = false, haveInit = false;
  uint64_t lo = 0, hi = 0, init = 0, vlo = 0, vhi = 0, align = 1;

  for (auto &seg : machoSegments(d)) {
    for (auto &s : seg.secs) {
      if (s.type == S_THREAD_LOCAL_REGULAR ||
          s.type == S_THREAD_LOCAL_ZEROFILL) {
        if (!haveLo || s.addr < lo)
          lo = s.addr;

        if (!haveLo || s.addr + s.size > hi)
          hi = s.addr + s.size;

        haveLo = true;
        if (s.align < 32 && ((uint64_t)1 << s.align) > align)
          align = (uint64_t)1 << s.align;

        if (s.type == S_THREAD_LOCAL_REGULAR) {
          init += s.size;
          haveInit = true;
        }
      } else if (s.type == S_THREAD_LOCAL_VARIABLES) {
        vlo = s.addr;
        vhi = s.addr + s.size;
        haveVars = true;
      }
    }
  }

  (void)haveInit;
  if (!haveLo || !haveVars)
    return false;

  r = TlsRange{vlo, vhi, lo, init, hi - lo, align};
  return true;
}
