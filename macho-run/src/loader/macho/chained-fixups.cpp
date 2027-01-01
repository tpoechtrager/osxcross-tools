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

// DynLoader's chained fixups (LC_DYLD_CHAINED_FIXUPS, <mach-o/fixup-chains.h>):
// each slot that needs work holds an import or a target, and the distance to
// the next one.
#include "macho/loader.h"
#include <algorithm>

// The page_start entries of dyld_chained_starts_in_segment: a page without
// chain, a page whose entry indexes a list of starts in the same array
// (MULTIPLE_CHAINS), and the mark of the last entry of such a list.
enum ChainedPageStart {
  NO_CHAIN = 0xffff,
  MULTIPLE_CHAINS = 0x8000,
  LAST_CHAIN = 0x8000
};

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

struct DynLoader::ChainedTarget {
  bool none;
  uint64_t v;
  int64_t addend;
};

struct DynLoader::ChainedSegment {
  uint32_t index;
  uint16_t format, pageSize;
  uint32_t maxValid;
  bool arm64e;
  uint64_t width, stride;
};

struct DynLoader::ChainedPage {
  uint64_t addr, len;
  uint8_t *host;
};

namespace {
struct ChainedImport {
  uint64_t nameOff;
  int64_t ordinal, addend;
  bool weak;
};

struct ChainedPointer {
  uint64_t next; // in units of the stride
  bool bind;
  uint64_t ordinal, addend; // of a bind
  uint64_t target;          // of a rebase: the value of the slot
};

// Entry I of the imports table at AT: dyld_chained_import and its variants with
// an addend.
ChainedImport chainedImport(const Bytes &d, uint64_t at, uint32_t format,
                            uint32_t i, const std::string &path) {
  ChainedImport im = {0, 0, 0, false};
  uint64_t &noff = im.nameOff;
  int64_t &ordinal = im.ordinal, &addend = im.addend;
  bool &weak = im.weak;

  if (format == PLAIN_IMPORT) {
    uint32_t v = get<uint32_t>(d, at + 4ull * i);
    noff = v >> 9;
    ordinal = v & 0xff;
    weak = v >> 8 & 1;

    if (ordinal > 0xf0)
      ordinal -= 256;
    // dyld_chained_import_addend: the addend is an int32_t
  } else if (format == IMPORT_ADDEND) {
    uint32_t v = get<uint32_t>(d, at + 8ull * i);
    addend = get<int32_t>(d, at + 8ull * i + 4);
    noff = v >> 9;
    ordinal = v & 0xff;
    weak = v >> 8 & 1;

    if (ordinal > 0xf0)
      ordinal -= 256;
  } else if (format == IMPORT_ADDEND64) {
    uint64_t v = get<uint64_t>(d, at + 16ull * i);
    addend = (int64_t)get<uint64_t>(d, at + 16ull * i + 8);
    noff = v >> 32;
    ordinal = v & 0xffff;
    weak = v >> 16 & 1;

    if (ordinal > 0xfff0)
      ordinal -= 65536;
  } else {
    throw Fail(EXIT_BAD_IMAGE, fmt("%s: unsupported chained imports format %u",
                                   path.c_str(), format));
  }

  return im;
}

// A slot of an arm64e chain (Arm64eSlot). MACHHEADER and SLIDE of the image.
ChainedPointer arm64ePointer(uint64_t raw, uint16_t format, uint64_t machHeader,
                             uint64_t slide) {
  const Arm64eSlot slot(raw);
  ChainedPointer p = {slot.next(), slot.bind(), 0, 0, 0};

  if (p.bind) {
    p.ordinal = slot.ordinal(format == POINTER_ARM64E_USERLAND24 ? 24 : 16);
    p.addend = slot.auth() ? 0 : (uint64_t)slot.addend();
  } else {
    p.target = slot.target(machHeader, slide, format != POINTER_ARM64E);
  }

  return p;
}

// DYLD_CHAINED_PTR_32.
ChainedPointer pointer32(uint64_t raw, uint32_t maxValid, uint64_t slide) {
  ChainedPointer p = {(raw >> 26) & 0x1f, (raw >> 31) != 0, 0, 0, 0};

  if (p.bind) {
    p.ordinal = raw & 0xfffff;
    p.addend = (raw >> 20) & 0x3f;
  } else {
    uint32_t target = raw & 0x3ffffff;

    // A target above maxValid is not an address: dyld stores target -
    // (0x04000000 + maxValid) / 2 (a small integer in a pointer slot),
    // unrelocated.
    p.target = target > maxValid
                   ? (uint32_t)(target - (0x04000000u + maxValid) / 2)
                   : target + slide;
  }

  return p;
}

// DYLD_CHAINED_PTR_64 and DYLD_CHAINED_PTR_64_OFFSET.
ChainedPointer pointer64(uint64_t raw, uint16_t format, uint64_t base,
                         uint64_t slide) {
  ChainedPointer p = {(raw >> 51) & 0xfff, (raw >> 63) != 0, 0, 0, 0};

  if (p.bind) {
    p.ordinal = raw & 0xffffff;
    p.addend = (raw >> 24) & 0xff;
  } else {
    uint64_t target = raw & 0xfffffffffull, high8 = (raw >> 36) & 0xff;
    p.target =
        (target + (format == POINTER64_OFFSET ? base : slide)) | (high8 << 56);
  }

  return p;
}

// The offsets of the chains in a page whose page_start entry is PS. INFO:
// dyld_chained_starts_in_segment, of STARTSSIZE bytes.
std::vector<uint16_t> pageChainStarts(const Bytes &d, uint64_t info,
                                      uint32_t startsSize, uint16_t ps,
                                      const std::string &path) {
  // One chain start, or the list that the entry indexes.
  std::vector<uint16_t> starts;

  if (ps & MULTIPLE_CHAINS) {
    for (uint32_t k = ps & ~MULTIPLE_CHAINS;; k++) {
      if (22 + 2ull * k + 2 > startsSize) {
        throw Fail(EXIT_BAD_IMAGE,
                   path +
                       ": chained fixups: the list of chain starts is cut off");
      }

      uint16_t e = get<uint16_t>(d, info + 22 + 2ull * k);

      starts.push_back(e & ~LAST_CHAIN);

      if (e & LAST_CHAIN)
        break;
    }
  } else {
    starts.push_back(ps);
  }

  return starts;
}
} // namespace

std::vector<DynLoader::ChainedTarget> DynLoader::chainedImports(Image *img) {
  const Bytes &d = img->d;
  const uint64_t off = img->chained[0];
  const uint32_t importsOff = get<uint32_t>(d, off + 8),
                 symbolsOff = get<uint32_t>(d, off + 12),
                 importsCount = get<uint32_t>(d, off + 16),
                 importsFormat = get<uint32_t>(d, off + 20);
  std::vector<ChainedTarget> targets;
  targets.reserve(importsCount);
  std::vector<std::string> missing;

  for (uint32_t i = 0; i < importsCount; i++) {
    const ChainedImport im =
        chainedImport(d, off + importsOff, importsFormat, i, img->path);
    std::string name = cstrAt(d, off + symbolsOff + im.nameOff);
    uint64_t v;

    if (!lookup(img, im.ordinal, name, v)) {
      if (!(im.weak || missingDylib(img, im.ordinal)))
        missing.push_back(name);

      // a missing weak import is 0, whatever the addend
      targets.push_back(ChainedTarget{true, 0, 0});
    } else {
      targets.push_back(ChainedTarget{false, v, im.addend});
    }
  }

  if (!missing.empty())
    undefined(img, missing);

  return targets;
}

void DynLoader::chain(Image *img, const ChainedSegment &seg,
                      const ChainedPage &at, uint16_t cs,
                      const std::vector<ChainedTarget> &targets) {
  const std::string &path = img->path;
  const uint32_t si = seg.index, maxValid = seg.maxValid;
  const uint16_t format = seg.format, pageSize = seg.pageSize;
  const bool arm64e = seg.arm64e;
  const uint64_t width = seg.width, stride = seg.stride,
                 base = img->base + img->slide;
  const uint64_t pageAddr = at.addr, pageLen = at.len;
  uint8_t *page = at.host;
  uint64_t addr = pageAddr + cs;

  for (;;) {
    uint64_t rel =
        addr - img->slide - (si < img->segs.size() ? img->segs[si].vmaddr : 0);

    if (si >= img->segs.size() || rel > img->segs[si].vmsize - width ||
        img->segs[si].vmsize < width) {
      throw Fail(EXIT_BAD_IMAGE,
                 fmt("%s: chained fixup at 0x%llx is outside segment %u",
                     path.c_str(), (unsigned long long)(addr - img->slide),
                     si));
    }

    uint64_t inPage = addr - pageAddr;

    if (inPage >= pageSize) {
      throw Fail(EXIT_BAD_IMAGE,
                 fmt("%s: a chain of fixups leaves its page at 0x%llx",
                     path.c_str(), (unsigned long long)(addr - img->slide)));
    }

    uint8_t *slot = page && inPage <= pageLen && width <= pageLen - inPage
                        ? page + inPage
                        : nullptr;
    uint64_t raw = 0;

    if (slot)
      memcpy(&raw, slot, width);
    else
      raw = rd(img, addr, width);

    const ChainedPointer p =
        arm64e                ? arm64ePointer(raw, format, base, img->slide)
        : format == POINTER32 ? pointer32(raw, maxValid, img->slide)
                              : pointer64(raw, format, base, img->slide);
    uint64_t val = p.target;

    if (p.bind) {
      if (p.ordinal >= targets.size()) {
        throw Fail(EXIT_BAD_IMAGE,
                   fmt("%s: chained bind to import %llu, but there are "
                       "%zu imports",
                       path.c_str(), (unsigned long long)p.ordinal,
                       targets.size()));
      }

      const ChainedTarget &t = targets[p.ordinal];
      val = t.none ? 0 : t.v + (uint64_t)t.addend + p.addend;
    }

    const Arm64eSlot slot64e(raw);

    if (arm64e && slot64e.auth() && val)
      signedSlots.push_back(slot64e.pointer(addr, val));
    else if (slot)
      memcpy(slot, &val, width);
    else
      wr(img, addr, val, width);

    if (p.next == 0)
      break;

    addr += p.next * stride;
  }
}

void DynLoader::chainedSegment(Image *img, uint64_t info, uint32_t si,
                               const std::vector<ChainedTarget> &targets) {
  const Bytes &d = img->d;
  const std::string &path = img->path;
  const uint64_t base = img->base + img->slide;
  uint16_t pageSize = get<uint16_t>(d, info + 4),
           format = get<uint16_t>(d, info + 6),
           pageCount = get<uint16_t>(d, info + 20);
  uint64_t segOff = get<uint64_t>(d, info + 8);

  const bool arm64e = format == POINTER_ARM64E ||
                      format == POINTER_ARM64E_USERLAND ||
                      format == POINTER_ARM64E_USERLAND24;

  if (!arm64e && format != POINTER64 && format != POINTER32 &&
      format != POINTER64_OFFSET) {
    throw Fail(EXIT_BAD_IMAGE, fmt("%s: unsupported chained pointer format %u",
                                   path.c_str(), format));
  }

  // The entries are 4 bytes in the 32-bit format and 8 bytes in the 64-bit
  // formats. Both link their next entry in units of 4 bytes, those of arm64e
  // in units of 8 bytes.
  uint64_t width = format == POINTER32 ? 4 : 8, stride = arm64e ? 8 : 4;
  uint32_t maxValid = get<uint32_t>(d, info + 16),
           startsSize = get<uint32_t>(d, info);
  const ChainedSegment seg = {si,     format, pageSize, maxValid,
                              arm64e, width,  stride};

  for (uint32_t pi = 0; pi < pageCount; pi++) {
    uint16_t ps = get<uint16_t>(d, info + 22 + 2ull * pi);

    if (ps == NO_CHAIN)
      continue;

    const std::vector<uint16_t> chainStarts =
        pageChainStarts(d, info, startsSize, ps, path);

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
    const ChainedPage at = {pageAddr, pageLen, page};

    for (uint16_t cs : chainStarts)
      chain(img, seg, at, cs, targets);
  }
}

void DynLoader::chainedFixups(Image *img) {
  const Bytes &d = img->d;
  uint64_t off = img->chained[0];
  const std::string &path = img->path;
  uint32_t version = get<uint32_t>(d, off),
           startsOff = get<uint32_t>(d, off + 4),
           symbolsFormat = get<uint32_t>(d, off + 24);
  if (version != 0 || symbolsFormat != 0)
    throw Fail(EXIT_BAD_IMAGE, path + ": unsupported chained fixups header");

  const std::vector<ChainedTarget> targets = chainedImports(img);
  uint64_t starts = off + startsOff;
  uint32_t segCount = get<uint32_t>(d, starts);

  for (uint32_t si = 0; si < segCount; si++) {
    uint32_t so = get<uint32_t>(d, starts + 4 + 4ull * si);

    if (so)
      chainedSegment(img, starts + so, si, targets);
  }
}
