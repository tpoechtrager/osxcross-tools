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

// Mapping a static image, and what every loaded image needs: its code made
// known to the CPU and an area for stubs. See macho/load.h.
#include "macho/file.h"
#include "macho/format.h"
#include "macho/load.h"

// The segments of an image that the loader cannot move: none for a dyld-linked
// PIE image.
static std::vector<SegInfo> fixedSegments(const Bytes &d) {
  if (get<uint32_t>(d, 12) == MhExecute &&
      (get<uint32_t>(d, 24) & (MhPie | MhDyldlink)) == (MhPie | MhDyldlink)) {
    return {};
  }

  std::vector<SegInfo> out;

  for (auto &s : machoSegments(d))
    if (s.name != "__PAGEZERO" && s.vmsize)
      out.push_back(s);

  return out;
}

uint64_t fixedLowest(const Bytes &d) {
  uint64_t lo = ~0ull;

  for (auto &s : fixedSegments(d))
    lo = std::min(lo, s.vmaddr);

  return lo;
}

uint64_t fixedHighest(const Bytes &d) {
  uint64_t hi = 0;

  for (auto &s : fixedSegments(d))
    hi = std::max(hi, s.vmaddr + s.vmsize);

  return hi;
}

void codeLoaded(Memory &mem, const Bytes &d, uint64_t slide) {
  for (auto &seg : machoSegments(d)) {
#if HAVE_DYNARMIC
    bool code = false;

    for (auto &s : seg.secs)
      code = code || s.code || s.name == "__mrunlibc";

    if (code)
      mem.imageLoaded(seg.vmaddr + slide, seg.vmsize);

#endif
    for (auto &s : seg.secs) {
      // The section of the C library (include/mrunlibc.h) has code without the
      // flag.
      if (s.code || s.name == "__mrunlibc")
        mem.codeAdded(s.addr + slide, s.size);
    }
  }
}

int segmentProtection(int initprot) {
  return (initprot & 1 ? MEM_R : 0) | (initprot & 2 ? MEM_W : 0) |
         (initprot & 4 ? MEM_X : 0);
}

void checkAddress(Memory &mem, uint64_t addr, uint64_t size,
                  const std::string &path, const std::string &seg) {
  if (addr + size > mem.highestAddress()) {
    throw Fail(EXIT_BAD_IMAGE,
               fmt("%s: segment %s at 0x%llx reaches above 0x%llx, where the "
                   "native mode keeps its helper: use "
                   "--unicorn",
                   path.c_str(), seg.c_str(), (unsigned long long)addr,
                   (unsigned long long)mem.highestAddress()));
  }

  if (addr < mem.lowestAddress()) {
    throw Fail(
        EXIT_BAD_IMAGE,
        fmt("%s: segment %s at 0x%llx lies below vm.mmap_min_addr of the host "
            "(%llu): link with "
            "-pagezero_size 0x10000, lower vm.mmap_min_addr or use --unicorn",
            path.c_str(), seg.c_str(), (unsigned long long)addr,
            (unsigned long long)mem.lowestAddress()));
  }
}

// Go runs on small stacks without a guard page and takes signals on another
// stack, so the stubs, which save registers below the red zone, could write
// into a neighbouring stack.
uint64_t stubSizeOf(const Memory &mem, const Bytes &d) {
  uint64_t size = 0;

  for (auto &seg : machoSegments(d)) {
    size = seg.name == "__TEXT" ? seg.vmsize : size;

    for (auto &s : seg.secs)
      if (s.name == "__go_buildinfo")
        return 0;
  }

  return size ? mem.stubSize(size) : 0;
}

uint64_t findStubs(Memory &mem, uint64_t lo, uint64_t hi, uint64_t size) {
  // What the loader maps later: the heap, the stack and the dylibs of a 32-bit
  // program lie from HeapBase to 2 GB, the dylibs of a 64-bit program from 12
  // GB up.
  auto usable = [&](uint64_t a) {
    if (a < mem.lowestAddress() ||
        (a + size > HeapBase && (a < 1ull << 31 || a + size > 3ull << 32))) {
      return false;
    }

    for (uint64_t p = a; p < a + size; p += PageSize) {
      uint8_t b;

      if (mem.read(p, &b, 1)) // the C library, or another segment
        return false;
    }

    return true;
  };
  const uint64_t unit = 0x10000, before = lo & ~(unit - 1),
                 behind = roundup(hi, unit);

  if (before > size && usable(before - size))
    return before - size;

  return size && usable(behind) ? behind : 0;
}

void patchImage(Memory &mem, const Bytes &d, uint64_t slide, uint64_t stubs,
                uint64_t stubSize) {
  for (auto &seg : machoSegments(d))
    if (stubs && seg.name == "__TEXT")
      mem.patchText(seg.vmaddr + slide, seg.vmsize, stubs, stubSize);
}

namespace {
struct StaticSegment {
  std::string name;
  uint64_t vmaddr, vmsize, fileoff, filesize;
  int initprot;
};
} // namespace

// Fails unless D is a static executable for BITS.
static void checkStaticHeader(const Bytes &d, const std::string &path,
                              int bits) {
  if (d.size() < 28)
    throw Fail(EXIT_BAD_IMAGE, path + ": too short for a Mach-O file");

  uint32_t magic = get<uint32_t>(d, 0), cpu = get<uint32_t>(d, 4),
           ftype = get<uint32_t>(d, 12), flags = get<uint32_t>(d, 24);
  if (bits == 64) {
    if (magic != MhMagic64 || (cpu != CpuTypeArm64 && cpu != CpuTypeX64))
      throw Fail(EXIT_BAD_IMAGE, path + ": not an arm64 or x86_64 Mach-O file");

  } else if (magic != MhMagic ||
             (cpu != CpuTypeArm && cpu != CpuTypeArm64Ilp32 &&
              cpu != CpuTypeI386)) {
    throw Fail(EXIT_BAD_IMAGE,
               path + ": not a 32-bit ARM, arm64_32 or i386 Mach-O file");
  }

  if (ftype != MhExecute) {
    throw Fail(EXIT_BAD_IMAGE,
               fmt("%s: not an executable (filetype %d)", path.c_str(), ftype));
  }

  if (flags & MhPie) {
    throw Fail(EXIT_BAD_IMAGE,
               path + ": PIE images are not supported (link with -no_pie)");
  }

  if (flags & MhDyldlink) {
    throw Fail(EXIT_BAD_IMAGE,
               path + ": dyld-linked image (link with -static)");
  }
}

// The segment command at offset O.
static StaticSegment staticSegment(const Bytes &d, uint64_t o, int bits) {
  StaticSegment s;
  s.name = name16(d, o + 8);

  if (bits == 32) {
    s.vmaddr = get<uint32_t>(d, o + 24);
    s.vmsize = get<uint32_t>(d, o + 28);
    s.fileoff = get<uint32_t>(d, o + 32);
    s.filesize = get<uint32_t>(d, o + 36);
    s.initprot = get<uint32_t>(d, o + 44);
  } else {
    s.vmaddr = get<uint64_t>(d, o + 24);
    s.vmsize = get<uint64_t>(d, o + 32);
    s.fileoff = get<uint64_t>(d, o + 40);
    s.filesize = get<uint64_t>(d, o + 48);
    s.initprot = get<int32_t>(d, o + 60);
  }

  return s;
}

// The address where the program starts, from the thread state of the
// LC_UNIXTHREAD at offset O.
static uint64_t unixThreadEntry(const Bytes &d, uint64_t o,
                                const std::string &path, int bits) {
  const uint32_t cpu = get<uint32_t>(d, 4);
  const uint32_t flavor = get<uint32_t>(d, o + 8),
                 count = get<uint32_t>(d, o + 12);
  const bool a32 = bits == 32 && cpu == CpuTypeArm64Ilp32;

  if (bits == 64 && cpu == CpuTypeX64) {
    if (flavor != X86ThreadState64 || count < 42) {
      throw Fail(EXIT_BAD_IMAGE, fmt("%s: unexpected thread state flavor %d",
                                     path.c_str(), flavor));
    }

    return get<uint64_t>(d, o + 16 + 8 * 16);
  }

  if (bits == 64 || a32) {
    if (flavor != ArmThreadState64 || count < 68) {
      throw Fail(EXIT_BAD_IMAGE, fmt("%s: unexpected thread state flavor %d",
                                     path.c_str(), flavor));
    }

    return get<uint64_t>(d, o + 16 + 8 * 32);
  }

  if (cpu == CpuTypeI386) {
    if (flavor != X86ThreadState32 || count < 16) {
      throw Fail(EXIT_BAD_IMAGE, fmt("%s: unexpected thread state flavor %d",
                                     path.c_str(), flavor));
    }

    return get<uint32_t>(d, o + 16 + 4 * 10); // eip of i386_thread_state_t
  }

  // ARM: bit 0 of the entry is set for Thumb
  if (flavor != 1 || count < 17) {
    throw Fail(EXIT_BAD_IMAGE, fmt("%s: unexpected thread state flavor %d",
                                   path.c_str(), flavor));
  }

  uint64_t entry = get<uint32_t>(d, o + 16 + 4 * 15);

  if (get<uint32_t>(d, o + 16 + 4 * 16) & 0x20)
    entry |= 1;

  return entry;
}

// Maps segment S of the file D, with its protection.
static void mapStaticSegment(Memory &mem, const Bytes &d,
                             const std::string &path, const StaticSegment &s) {
  if (s.vmaddr & (PageSize - 1)) {
    throw Fail(EXIT_BAD_IMAGE,
               path + ": segment " + s.name + " is not page aligned");
  }

  if (s.fileoff + s.filesize > d.size()) {
    throw Fail(EXIT_BAD_IMAGE,
               path + ": segment " + s.name + " exceeds the file");
  }

  if (s.vmaddr + s.vmsize >= StackTop - stackSize &&
      s.vmaddr < StackTop + PageSize) {
    throw Fail(EXIT_BAD_IMAGE,
               path + ": segment " + s.name + " overlaps the stack");
  }

  if (inHeap(s.vmaddr) || inHeap(s.vmaddr + s.vmsize - 1)) {
    throw Fail(EXIT_BAD_IMAGE,
               path + ": segment " + s.name + " overlaps the heap area");
  }

  uint64_t size = roundup(s.vmsize);
  checkAddress(mem, s.vmaddr, size, path, s.name);

  // Write while the pages are writable, then apply the segment's protection.
  mem.mmapOrDie(s.vmaddr, size, MEM_ALL);
  mem.mustWrite(s.vmaddr, d.data() + s.fileoff, s.filesize);

  if (!mem.protect(s.vmaddr, size, segmentProtection(s.initprot)))
    throw Fail(EXIT_INTERNAL, "internal error: mem_protect");
}

uint64_t loadMacho(Memory &mem, const Bytes &d, const std::string &path,
                   int bits) {
  checkStaticHeader(d, path, bits);
  LoadCommands commands(d, bits == 32 ? 28 : 32);
  uint32_t cmd;
  uint64_t o;
  bool haveEntry = false;
  uint64_t entry = 0;
  std::vector<StaticSegment> segs;

  while (commands.next(cmd, o)) {
    if (cmd == (bits == 32 ? LC_SEGMENT : LC_SEGMENT_64)) {
      segs.push_back(staticSegment(d, o, bits));
    } else if (cmd == LC_UNIXTHREAD) {
      entry = unixThreadEntry(d, o, path, bits);
      haveEntry = true;
    } else if (!isHarmlessCmd(cmd)) {
      throw unsupportedCmd(path, cmd);
    }
  }

  if (!haveEntry)
    throw Fail(EXIT_BAD_IMAGE, path + ": no LC_UNIXTHREAD");

  for (auto &s : segs)
    if (s.vmsize != 0 && s.name != "__PAGEZERO")
      mapStaticSegment(mem, d, path, s);

  codeLoaded(mem, d, 0);
  return entry;
}

uint64_t loadImage(Memory &mem, const Bytes &d, const std::string &path) {
  if (imageIs64(d) || imageIsX86(d))
    return loadMacho(mem, d, path, 64);

  return loadMacho(mem, d, path, 32);
}
