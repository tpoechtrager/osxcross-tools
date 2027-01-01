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

// DynLoader: reading one dylib, choosing its address and mapping it.
#include "macho/file.h"
#include "macho/load.h"
#include "macho/loader.h"
#include <algorithm>

static const char *armName(uint32_t sub) {
  switch (sub) {
  case ARM_V6:
    return "armv6";
  case ARM_V7:
    return "armv7";
  case ARM_V7S:
    return "armv7s";
  case ARM_V7K:
    return "armv7k";
  }

  return nullptr;
}

static std::string armNameStr(uint32_t sub) {
  const char *n = armName(sub);
  return n ? n : fmt("ARM subtype %u", sub);
}

Image *DynLoader::loadDylib(const std::string &path, const std::string &real,
                            Image *loader) {
  Image *main = images[0];
  Bytes d = readDylibImage(path, main->cpu, main->sub, want, haswell);

  if (d.size() < 32) {
    throw Fail(EXIT_BAD_IMAGE,
               path + ": not a Mach-O file for this architecture");
  }

  uint32_t magic = get<uint32_t>(d, 0), cpu = get<uint32_t>(d, 4),
           sub = get<uint32_t>(d, 8) & 0xffffff;

  if (cpu != main->cpu || magic != (wide ? MhMagic64 : MhMagic)) {
    throw Fail(EXIT_BAD_IMAGE,
               path + ": not a dylib of the architecture of " + main->path);
  }

  // the subtypes that a processor runs; armv7k has another ABI
  if (cpu == CpuTypeArm) {
    bool ok = false;

    switch (want) {
    case ARM_V6:
      ok = sub == ARM_V6;
      break;

    case ARM_V7:
      ok = sub == ARM_V6 || sub == ARM_V7;
      break;

    case ARM_V7S:
      ok = sub == ARM_V6 || sub == ARM_V7 || sub == ARM_V7S;
      break;

    case ARM_V7K:
      ok = sub == ARM_V7K;
      break;
    }

    if (!ok || (sub == ARM_V7K) != (main->sub == ARM_V7K)) {
      throw Fail(EXIT_BAD_IMAGE, path + ": a dylib for " + armNameStr(sub) +
                                     ", which a program for " +
                                     armNameStr(main->sub) +
                                     " on this processor cannot use");
    }
  }

  // The code of an arm64 dylib uses signed pointers as they are. The images of
  // the launch are all mapped before the checks begin.
  if (mem.checksPointers() && sub != CpuSubtypeArm64e) {
    throw Fail(EXIT_BAD_IMAGE,
               path + ": an arm64 dylib in an arm64e program with pointer "
                      "authentication (use --no-ptrauth)");
  }

  if (cpu == CpuTypeArm64 && sub == CpuSubtypeArm64e && !main->arm64e() &&
      !arm64eAllowed) {
    throw Fail(EXIT_BAD_IMAGE,
               path + ": an arm64e dylib in a running arm64 program, whose CPU "
                      "authenticates pointers "
                      "(link the dylib to the program, or use --unicorn)");
  }

  owned.emplace_back(new Image(path, std::move(d), wide));
  Image *img = owned.back().get();

  if (img->ftype != MhDylib && !(img->ftype == MhBundle && openingBundle)) {
    throw Fail(EXIT_BAD_IMAGE,
               fmt("%s: not a dylib (filetype %u)", path.c_str(), img->ftype));
  }

  img->loader = loader;

  // Place it: all segments keep their distance, the dylib starts at the next
  // free address.
  uint64_t lo = ~0ull;

  for (auto &s : img->segs)
    if (s.name != "__PAGEZERO" && s.vmsize)
      lo = std::min(lo, s.vmaddr);

  // The area for stubs is in front of it: __TEXT is the first segment, and a
  // branch reaches 128 MB.
  uint64_t size = roundup(img->segEnd() - lo, page);
  img->stubSize = stubSizeOf(mem, img->d);
  img->mapSize = img->stubSize + size;
  img->mapLo = place(img->mapSize);
  img->stubs = img->stubSize ? img->mapLo : 0;
  img->slide = img->mapLo + img->stubSize - lo;
  img->handle = (uint64_t)owned.size() << 4;
  map(img);
  images.push_back(img);
  img->realPath = real;
  byPath[real] = img;
  return img;
}

// The address for SIZE bytes of a dylib: the space of a dylib that dlclose
// unloaded, or the next free address. A gap of 64 KB stays after each dylib.
uint64_t DynLoader::place(uint64_t size) {
  for (size_t i = 0; i < freeRanges.size(); i++) {
    auto &r = freeRanges[i];

    uint64_t need = roundup(size + 0x10000, 0x10000);

    if (r.second >= need) {
      uint64_t b = r.first;
      r.first += need;
      r.second -= need;

      if (!r.second)
        freeRanges.erase(freeRanges.begin() + i);

      return b;
    }
  }

  uint64_t b = roundup(nextBase, 0x10000);
  nextBase = b + size + 0x10000;
  return b;
}

void DynLoader::map(Image *img) {
  for (size_t si = 0; si < img->segs.size(); si++) {
    SegCmd &s = img->segs[si];

    if (s.vmsize == 0 || s.name == "__PAGEZERO")
      continue;

    uint64_t addr = s.vmaddr + img->slide;
    if (s.vmaddr & (page - 1)) {
      throw Fail(EXIT_BAD_IMAGE,
                 img->path + ": segment " + s.name + " is not page aligned");
    }

    if (s.fileoff + s.filesize > img->d.size()) {
      throw Fail(EXIT_BAD_IMAGE,
                 img->path + ": segment " + s.name + " exceeds the file");
    }

    if (((inHeap(addr) || inHeap(addr + s.vmsize - 1)) ||
         (addr + s.vmsize >= StackTop - stackSize &&
          addr < StackTop + PageSize)) &&
        img->isMain()) {
      throw Fail(EXIT_BAD_IMAGE, img->path + ": segment " + s.name +
                                     " overlaps the heap or the stack");
    }

    checkAddress(mem, addr, roundup(s.vmsize, page), img->path, s.name);

    if (!mem.mapFile(addr, roundup(s.vmsize, page), MEM_ALL, img->d, s.fileoff,
                     s.filesize, (s.initprot & 2) != 0)) {
      while (si-- > 0) { // dlopen goes on after this error
        const SegCmd &mapped = img->segs[si];

        if (mapped.vmsize && mapped.name != "__PAGEZERO")
          mem.unmap(mapped.vmaddr + img->slide, roundup(mapped.vmsize, page));
      }

      throw Fail(EXIT_BAD_IMAGE,
                 fmt("%s: segment %s at 0x%llx overlaps another image",
                     img->path.c_str(), s.name.c_str(),
                     (unsigned long long)addr));
    }
  }

  if (get<uint32_t>(img->d, 4) == CpuTypeArm64)
    redirectThreadRegister(img);
}
