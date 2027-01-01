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

// DynLoader: the program as a whole. It loads the program and its dylibs, binds
// them, reads their interposing tuples and maps the page that stands for dyld.
// See macho/loader.h.
#include "macho/load.h"
#include "support/path.h"
#include "macho/loader.h"
#include <algorithm>
#include <functional>

// dylibs of an arm64 program, one after the other
static const uint64_t Dylib64Base = 0x300000000ull;
// dylibs of a 32-bit program, above the stack
static const uint64_t Dylib32Base = 0x78000000ull;

static char standinObj;
Image *const Standin = reinterpret_cast<Image *>(&standinObj);

DynLoader::DynLoader(Memory &m, const SymMap &s, const ArchInfo &arch,
                     const CpuModel &model,
                     const std::vector<std::string> &dirs,
                     const std::string &rt)
    : mem(m), syms(s), wide(arch.wide), want(model.subtype), libDirs(dirs),
      rtDir(rt), page(arch.page) {
  // Lazy pointers are bound at once, so the binder is never called.
  auto it = s.find("_abort");
  syms["dyld_stub_binder"] = it == s.end() ? 0 : it->second;
  const std::string pre = "_mrun_interpose_";

  for (auto &e : s) {
    if (e.first.compare(0, pre.size(), pre) == 0) {
      const std::string name = e.first.substr(pre.size());
      auto fn = s.find("_" + name), real = s.find("_mrun_real_" + name);

      if (fn != s.end() && real != s.end())
        libcInterposable.push_back({fn->second, real->second, e.second});
    }
  }
  nextBase = wide ? Dylib64Base : Dylib32Base;
}

void DynLoader::load(const Bytes &d, const std::string &path) {
  owned.emplace_back(new Image(path, d, wide));
  Image *mainimg = owned.back().get();

  if (mainimg->ftype != MhExecute) {
    throw Fail(EXIT_BAD_IMAGE, fmt("%s: not an executable (filetype %u)",
                                   path.c_str(), mainimg->ftype));
  }

  uint64_t mainSym = 0;
  bool mainWeak;
  bool hasMain = mainimg->findExport("_main", mainSym, mainWeak);

  if (!mainimg->hasEntryoff &&
      !(mainimg->unixthread && (hasMain || mainimg->threadEntry))) {
    throw Fail(EXIT_BAD_IMAGE, path + ": no LC_MAIN");
  }

  // The host refuses the low pages that a 32-bit program starts in
  // (vm.mmap_min_addr; 0x1000 for i386, 0x4000 for armv7). A PIE program moves
  // up, as dyld would slide it anyway.
  uint64_t lo = ~0ull, lowest = mem.lowestAddress();

  for (auto &s : mainimg->segs)
    if (s.name != "__PAGEZERO" && s.vmsize)
      lo = std::min(lo, s.vmaddr);

  if ((mainimg->flags & MhPie) && lo < lowest)
    mainimg->slide = roundup(lowest, 0x10000) - lo;

  images.push_back(mainimg);
  mainimg->realPath = realPath(path);
  byPath[mainimg->realPath] = mainimg;
  mainimg->handle = (uint64_t)owned.size() << 4;
  map(mainimg);
  mainimg->stubSize = stubSizeOf(mem, d);

  if (mainimg->stubSize) {
    mainimg->stubs =
        findStubs(mem, lo + mainimg->slide, mainimg->segEnd() + mainimg->slide,
                  mainimg->stubSize);
  }

  loadDeps(mainimg);
  mainAddress = mainSym;

  for (Image *img : images)
    img->pinned = true; // dyld never unloads the images of the launch
}

const Image *DynLoader::notArm64e() const {
  for (Image *img : images)
    if (!img->arm64e())
      return img;

  return nullptr;
}

bool DynLoader::hasArm64eDylib() const {
  for (Image *img : images)
    if (img != images[0] && img->arm64e())
      return true;

  return false;
}

uint64_t DynLoader::bind() {
  Image *mainimg = images[0];

  // Interposing: the dylibs with __interpose first, so that their tuples hold
  // addresses when the others are bound. As with dyld, only dylibs of the
  // launch interpose.
  for (size_t i = 1; i < images.size(); i++)
    readInterposing(images[i]);

  for (auto &f : libcInterposable) {
    auto it = interposed.find(f.real);

    if (it != interposed.end()) {
      if (images[0]->arm64e())
        mem.writeAuthPointers({{f.ptr, it->second, 0, false, 0}});
      else
        mem.writeWord(f.ptr, it->second, images[0]->w);
    }
  }

  for (size_t i = 0; i < images.size(); i++)
    if (!interposers.count(images[i]))
      fix(images[i]); // images are not added by fix

  for (Image *img : images) {
    for (auto &s : img->segs) {
      if (s.vmsize == 0 || s.name == "__PAGEZERO")
        continue;

      if (!mem.protect(s.vmaddr + img->slide, roundup(s.vmsize, page),
                       segmentProtection(s.initprot))) {
        throw Fail(EXIT_INTERNAL, "internal error: mem_protect");
      }
    }

    patchImage(mem, img->d, img->slide, img->stubs, img->stubSize);
    codeLoaded(mem, img->d, img->slide);
  }

  mapDyldHeader();

  if (!mainimg->hasEntryoff) {
    // The start code of crt1.o needs functions of an old libSystem. A program
    // without main, such as one of Go's own linker, begins in its start code.
    startsLikeKernel = !mainAddress;
    return mainAddress ? mainAddress : mainimg->threadEntry + mainimg->slide;
  }

  uint64_t addr = mainimg->base + mainimg->slide + mainimg->entryoff;
  if (mainAddress & 1)
    addr |= 1;

  return addr;
}

// The dylibs in the order of their initialization: the dependencies of an image
// before it.
std::vector<Image *> DynLoader::initOrder() {
  std::vector<Image *> done;
  std::unordered_set<Image *> seen;
  std::function<void(Image *)> visit = [&](Image *k) {
    if (!k || k == Standin || seen.count(k))
      return;

    seen.insert(k);

    for (Image *di : k->depImages)
      visit(di);

    done.push_back(k);
  };
  visit(images[0]);
  std::vector<Image *> out;

  for (Image *k : done)
    if (k != images[0])
      out.push_back(k);

  return out;
}

// The tuples (replacement, function) of the section __interpose (S_INTERPOSING)
// of the dylib IMG, which is fixed up for that.
void DynLoader::readInterposing(Image *img) {
  for (auto &seg : machoSegments(img->d)) {
    for (auto &s : seg.secs) {
      if (s.type != 0xd && s.name != "__interpose")
        continue;

      if (!interposers.count(img)) {
        interposing = img;
        fix(img);
        interposing = nullptr;
        interposers.insert(img);
      }

      for (uint64_t o = 0; o + 2 * img->w <= s.size; o += 2 * img->w) {
        uint64_t repl =
                     mem.stripPointer(rd(img, s.addr + img->slide + o, img->w)),
                 orig = mem.stripPointer(
                     rd(img, s.addr + img->slide + o + img->w, img->w));

        if (repl && orig)
          interposed[realDefinition(orig)] = repl;
      }
    }
  }
}

// A page that stands for the image of dyld (mrun_dyld_header of
// macho-runtime/dyld/dyld-images.c): a mach header of type MH_DYLINKER with one
// segment __TEXT over the page and the install name /usr/lib/dyld. It is mapped
// on its own, so that it starts a memory region (AddressSanitizer looks for
// dyld that way without a shared cache).
void DynLoader::mapDyldHeader() {
  auto sym = syms.find("_mrun_dyld_header");

  if (sym == syms.end())
    return;

  const int w = images[0]->w;
  const uint64_t addr = place(page);
  Bytes seg, id, b;
  const char text[16] = "__TEXT", name[] = "/usr/lib/dyld";
  pushWord(seg, w == 8 ? 0x19 : 0x1, 4); // LC_SEGMENT_64, LC_SEGMENT
  pushWord(seg, w == 8 ? 72 : 56, 4);

  for (char c : text)
    seg.pushBack((uint8_t)c);

  // vmaddr, vmsize, fileoff, filesize
  for (uint64_t v : {addr, page, (uint64_t)0, page})
    pushWord(seg, v, w);

  // maxprot, initprot (read only, as mapped), nsects, flags
  for (uint32_t v : {1u, 1u, 0u, 0u})
    pushWord(seg, v, 4);

  pushWord(id, 0xf, 4); // LC_ID_DYLINKER
  pushWord(id, 32, 4);
  pushWord(id, 12, 4); // offset of the name

  for (char c : name)
    id.pushBack((uint8_t)c);

  id.resize(32);
  const Bytes &m = images[0]->d;
  pushWord(b, w == 8 ? 0xfeedfacf : 0xfeedface, 4);
  pushWord(b, get<uint32_t>(m, 4), 4); // cputype of the program
  // cpusubtype without the capability bits
  pushWord(b, get<uint32_t>(m, 8) & 0xffffff, 4);
  pushWord(b, 7, 4); // MH_DYLINKER
  pushWord(b, 2, 4); // ncmds, sizeofcmds, flags
  pushWord(b, seg.size() + id.size(), 4);
  pushWord(b, 0, 4);

  if (w == 8)
    pushWord(b, 0, 4);

  b.insert(b.end(), seg.begin(), seg.end());
  b.insert(b.end(), id.begin(), id.end());
  mem.mmapOrDie(addr, page, MEM_R);
  mem.writeBytes(addr, b);
  mem.writeWord(sym->second, addr, w);
}
