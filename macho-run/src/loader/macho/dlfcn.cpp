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

// dlopen, dlsym, dlclose and dladdr of the running program, for Call::DYLD
// (syscalls/system/dyld.cpp).
#include "macho/load.h"
#include "support/path.h"
#include "macho/loader.h"
#include <algorithm>
#include <functional>

namespace {
// <dlfcn.h> of the SDKs.
enum : uint64_t {
  RTLD_LOCAL = 0x4,
  RTLD_GLOBAL = 0x8,
  RTLD_NOLOAD = 0x10,
  RTLD_NODELETE = 0x80
};
const int64_t RtldNext = -1, RtldDefault = -2, RtldSelf = -3, RtldMainOnly = -5;
// The handle of the C library image. Handles of images are multiples of 16.
const uint64_t LibsystemHandle = 8;

std::string handleName(int64_t h) {
  switch (h) {
  case RtldNext:
    return "RTLD_NEXT";
  case RtldDefault:
    return "RTLD_DEFAULT";
  case RtldSelf:
    return "RTLD_SELF";
  case RtldMainOnly:
    return "RTLD_MAIN_ONLY";
  }

  return fmt("0x%llx", (unsigned long long)h);
}
} // namespace

Image *DynLoader::imageAt(uint64_t addr) {
  for (Image *k : images) {
    for (auto &s : k->segs) {
      uint64_t lo = s.vmaddr + k->slide;

      if (s.name != "__PAGEZERO" && s.vmsize && addr >= lo &&
          addr - lo < s.vmsize) {
        return k;
      }
    }
  }

  return nullptr;
}

bool DynLoader::isCode(uint64_t addr) {
  const Image *img = imageAt(addr);
  const uint64_t linked = img ? addr - img->slide : addr;

  for (auto &seg : machoSegments(img ? img->d : ld)) {
    for (auto &s : seg.secs) {
      // The section of the C library (include/mrunlibc.h) has code without the
      // flag.
      if ((s.code || s.name == "__mrunlibc") && linked >= s.addr &&
          linked - s.addr < s.size) {
        return true;
      }
    }
  }

  return false;
}

Image *DynLoader::fromHandle(uint64_t h) {
  if (!h || (h & 15) || (h >> 4) > owned.size())
    return nullptr;

  Image *k = owned[(h >> 4) - 1].get();
  return k->loaded &&
                 std::find(pending.begin(), pending.end(), k) == pending.end()
             ? k
             : nullptr;
}

// The images of ONLY that ROOT needs, dependencies before the images that need
// them.
std::vector<Image *>
DynLoader::initOrderOf(Image *root, const std::unordered_set<Image *> &only) {
  std::vector<Image *> out;
  std::unordered_set<Image *> seen;
  std::function<void(Image *)> visit = [&](Image *k) {
    if (!k || k == Standin || !only.count(k) || seen.count(k))
      return;

    seen.insert(k);

    for (Image *di : k->depImages)
      visit(di);

    out.push_back(k);
  };
  visit(root);
  return out;
}

// Unmaps what a dlopen has loaded since MARK.
void DynLoader::discardSince(const LoadMark &mark) {
  for (size_t i = mark.images; i < images.size(); i++) {
    Image *k = images[i];

    for (auto &s : k->segs)
      if (s.vmsize && s.name != "__PAGEZERO")
        mem.unmap(s.vmaddr + k->slide, roundup(s.vmsize, page));

    if (k->stubs)
      mem.unmap(k->stubs, k->stubSize);

    k->loaded = false;

    for (auto it = byPath.begin(); it != byPath.end();)
      it = it->second == k ? byPath.erase(it) : std::next(it);
  }

  for (size_t i = mark.owned; i < owned.size(); i++)
    owned[i]->dropFile();

  images.resize(mark.images);
  nextBase = mark.nextBase;
  freeRanges = mark.freeRanges;
}

// Fixes up the images from index FIRST on and gives their memory the final
// protection.
void DynLoader::finishImages(size_t first) {
  for (size_t i = first; i < images.size(); i++)
    fix(images[i]);

  for (size_t i = first; i < images.size(); i++) {
    for (auto &s : images[i]->segs) {
      if (s.vmsize && s.name != "__PAGEZERO" &&
          !mem.protect(s.vmaddr + images[i]->slide, roundup(s.vmsize, page),
                       segmentProtection(s.initprot))) {
        throw Fail(EXIT_INTERNAL, "internal error: mem_protect");
      }
    }

    patchImage(mem, images[i]->d, images[i]->slide, images[i]->stubs,
               images[i]->stubSize);
    codeLoaded(mem, images[i]->d, images[i]->slide);
  }
}

// Enters the images from index FIRST on, which a dlopen with MODE has loaded,
// into the tables of the runtime.
void DynLoader::publishImages(size_t first, uint64_t mode) {
  for (size_t i = first; i < images.size(); i++) {
    Image *k = images[i];
    size_t s = 0;

    while (s < slots.size() && (slots[s] || (int)s == standinSlot))
      s++;

    if (s == slots.size())
      slots.push_back(nullptr);

    slots[s] = k;
    k->slot = (int)s;
    writeSlot(s);
    writeTls(k);

    if (mode & RTLD_LOCAL && !(mode & RTLD_GLOBAL))
      k->global = false;
  }
}

uint64_t DynLoader::dlopen(const std::string &path, uint64_t mode,
                           uint64_t caller,
                           std::vector<std::array<uint64_t, 5>> &inits,
                           std::string &err, bool preflight) {
  const std::string what =
      fmt("dlopen(%s, 0x%04llX): ", path.c_str(), (unsigned long long)mode);
  Image *from = imageAt(caller);

  if (!from)
    from = images[0];

  const LoadMark mark = {images.size(), owned.size(), nextBase, freeRanges};
  const size_t before = mark.images;
  Image *img = nullptr;

  try {
    bool found;
    openingBundle = true;
    img = find(path, from, found, (mode & RTLD_NOLOAD) != 0);
    openingBundle = false;

    if (!found) {
      if (mode & RTLD_NOLOAD)
        return 0;

      std::string tried;

      for (auto &c : candidates(path, from))
        tried += (tried.empty() ? "'" : ", '") + c + "' (no such file)";

      err = what + "tried: " + tried;
      return 0;
    }

    if (img == Standin)
      return LibsystemHandle;

    if (images.size() > before) {
      loadDeps(img);
      finishImages(before);
    }
  } catch (Fail &f) {
    openingBundle = false;

    discardSince(mark);
    err = what + f.what();
    return 0;
  }

  if (preflight) {
    discardSince(mark);
    return 1;
  }

  // The new images: entries in mrun_images (a free one first) and
  // mrun_tls_info, initializers.
  std::unordered_set<Image *> fresh(images.begin() + before, images.end());

  publishImages(before, mode);

  for (Image *k : initOrderOf(img, fresh))
    inits.push_back(initEntry(k));

  // Without RTLD_LOCAL, dyld makes the image global, also one that is loaded
  // already.
  if (!(mode & RTLD_LOCAL) || (mode & RTLD_GLOBAL))
    img->global = true;

  if (mode & RTLD_NODELETE)
    img->pinned = true;

  img->dlRefs++;
  return img->handle;
}

bool DynLoader::searchFrom(const std::vector<Image *> &order,
                           const std::string &name, uint64_t &addr) {
  bool weak;

  for (Image *k : order)
    if (search(k, name, addr, weak))
      return true;

  return false;
}

uint64_t DynLoader::dlsym(uint64_t handle, const std::string &sym,
                          uint64_t caller, std::string &err) {
  const std::string name = "_" + sym; // the C name: dyld adds the underscore
  const int64_t h = (int64_t)handle;
  std::vector<Image *> order;

  if (h == RtldDefault) {
    for (Image *k : images)
      if (k->global)
        order.push_back(k);

    order.push_back(Standin);
  } else if (h == RtldMainOnly) {
    order.push_back(images[0]);
  } else if (h == RtldNext || h == RtldSelf) {
    // The images after the caller's (RTLD_NEXT) or from it on (RTLD_SELF), in
    // load order. The C library image counts as the last one.
    Image *from = imageAt(caller);

    if (from) {
      auto it = std::find(images.begin(), images.end(), from);

      if (h == RtldNext)
        ++it;

      order.assign(it, images.end());
      order.push_back(Standin);
    } else if (h == RtldSelf) {
      order.push_back(Standin);
    }
  } else if (handle == LibsystemHandle) {
    order.push_back(Standin);
  } else {
    Image *k = fromHandle(handle);

    if (!k) {
      err = fmt("dlsym(%s, %s): invalid handle", handleName(h).c_str(),
                sym.c_str());
      return 0;
    }

    // The image and the dylibs it depends on, breadth first.
    std::unordered_set<Image *> seen{k};
    order.push_back(k);

    for (size_t i = 0; i < order.size(); i++) {
      if (order[i] == Standin)
        continue;

      for (Image *di : order[i]->depImages)
        if (di && seen.insert(di).second)
          order.push_back(di);
    }
  }

  uint64_t addr;

  if (searchFrom(order, name, addr)) {
    // As on macOS 26: the replacement of an interposed function, for every
    // handle and also for the interposer itself (RTLD_NEXT included).
    // AddressSanitizer checks with dlsym(RTLD_DEFAULT, "puts") that its
    // interposing works.
    return interposedAddress(addr);
  }

  err = fmt("dlsym(%s, %s): symbol not found", handleName(h).c_str(),
            sym.c_str());
  return 0;
}

bool DynLoader::dlclose(uint64_t handle,
                        std::vector<std::array<uint64_t, 5>> &gone,
                        std::string &err) {
  if (handle == LibsystemHandle)
    return true;

  Image *k = fromHandle(handle);

  if (!k || k->dlRefs == 0) {
    err =
        fmt("dlclose(%s): invalid handle", handleName((int64_t)handle).c_str());
    return false;
  }

  if (--k->dlRefs > 0 || k->pinned)
    return true;

  // Unload every image that neither the launch, RTLD_NODELETE nor an open
  // handle keeps, directly or as a dependency.
  std::unordered_set<Image *> live;
  std::function<void(Image *)> keep = [&](Image *x) {
    if (!x || x == Standin || live.count(x))
      return;

    live.insert(x);

    for (Image *di : x->depImages)
      keep(di);
  };

  for (Image *x : images)
    if (x->pinned || x->dlRefs > 0)
      keep(x);

  std::unordered_set<Image *> dead;

  for (Image *x : images)
    if (!live.count(x))
      dead.insert(x);

  // Terminators of an image run before those of the dylibs it needs.
  std::vector<Image *> order;
  std::unordered_set<Image *> done;

  for (Image *x : images) {
    if (dead.count(x)) {
      for (Image *y : initOrderOf(x, dead))
        if (done.insert(y).second)
          order.push_back(y);
    }
  }

  std::reverse(order.begin(), order.end());

  for (Image *x : order) {
    uint64_t term = 0, nterm = 0;

    for (auto &seg : machoSegments(x->d)) {
      for (auto &s : seg.secs) {
        if (s.type == S_MOD_TERM_FUNC_POINTERS) {
          term = s.addr + x->slide;
          nterm = s.size / x->w;
        }
      }
    }

    gone.push_back(
        {{x->base + x->slide, x->segEnd() + x->slide, term, nterm, x->slide}});
    pending.push_back(x);
  }

  images.erase(std::remove_if(images.begin(), images.end(),
                              [&](Image *x) { return dead.count(x) != 0; }),
               images.end());

  for (auto it = byPath.begin(); it != byPath.end();)
    it = dead.count(it->second) ? byPath.erase(it) : std::next(it);

  return true;
}

void DynLoader::unloadPending() {
  for (Image *k : pending) {
    for (auto &s : k->segs)
      if (s.vmsize && s.name != "__PAGEZERO")
        mem.unmap(s.vmaddr + k->slide, roundup(s.vmsize, page));

    if (k->stubs)
      mem.unmap(k->stubs, k->stubSize);

    if (k->slot >= 0) {
      slots[k->slot] = nullptr;
      writeSlot(k->slot);
      k->slot = -1;
    }

    freeRanges.push_back({k->mapLo, roundup(k->mapSize + 0x10000, 0x10000)});
    k->loaded = false;
    k->dropFile();
  }

  pending.clear();
}

// The symbol of the image D (slid by SLIDE) nearest at or below ADDR: its
// address and the address of its name in the program, 0 when __LINKEDIT is not
// mapped.
bool DynLoader::symbolNear(const Bytes &d, uint64_t slide, uint64_t addr,
                           uint64_t &symAddr, uint64_t &nameAddr) {
  bool w64 = get<uint32_t>(d, 0) == MhMagic64;
  LoadCommands commands(d, w64 ? 32 : 28);
  uint32_t cmd;
  uint64_t o, symoff = 0, nsyms = 0, stroff = 0, strsize = 0;

  while (commands.next(cmd, o)) {
    if (cmd == LC_SYMTAB) {
      symoff = get<uint32_t>(d, o + 8);
      nsyms = get<uint32_t>(d, o + 12);
      stroff = get<uint32_t>(d, o + 16);
      strsize = get<uint32_t>(d, o + 20);
    }
  }

  const uint64_t step = w64 ? 16 : 12;
  const bool arm32 = get<uint32_t>(d, 4) == CpuTypeArm;
  bool found = false, thumb = false;
  uint32_t best = 0;

  for (uint64_t i = 0; i < nsyms; i++) {
    uint64_t s = symoff + step * i;
    uint8_t type = get<uint8_t>(d, s + 4);

    // a debugging symbol, or not N_SECT
    if ((type & 0xe0) || (type & 0x0e) != 0x0e)
      continue;

    uint64_t v =
        (w64 ? get<uint64_t>(d, s + 8) : get<uint32_t>(d, s + 8)) + slide;

    if (v <= addr && (!found || v > symAddr)) {
      found = true;
      symAddr = v;
      best = get<uint32_t>(d, s);
      thumb = arm32 && (get<uint16_t>(d, s + 6) & 0x8); // N_ARM_THUMB_DEF
    }
  }

  if (thumb)
    symAddr |= 1; // as dyld: the address that a call takes

  if (!found || best >= strsize)
    return false;

  nameAddr = 0;

  for (auto &seg : machoSegments(d)) {
    if (seg.name == "__LINKEDIT") {
      uint64_t fileoff = 0;
      LoadCommands c2(d, w64 ? 32 : 28);

      while (c2.next(cmd, o)) {
        if ((cmd == LC_SEGMENT_64 || cmd == LC_SEGMENT) &&
            !strncmp((const char *)d.data() + o + 8, "__LINKEDIT", 16)) {
          fileoff = cmd == LC_SEGMENT_64 ? get<uint64_t>(d, o + 40)
                                         : get<uint32_t>(d, o + 32);
        }
      }

      uint64_t a = seg.vmaddr + slide + stroff + best - fileoff;
      uint8_t c;

      if (stroff + best >= fileoff && mem.read(a, &c, 1))
        nameAddr = c == '_' ? a + 1 : a; // dladdr gives the C name
    }
  }

  return true;
}

bool DynLoader::dladdr(uint64_t addr, uint64_t out[4]) {
  Image *k = imageAt(addr);
  const Bytes *d = nullptr;
  uint64_t slide = 0, mh = 0;
  int slot = -1;

  if (k) {
    d = &k->d;
    slide = k->slide;
    mh = k->base + k->slide;
    slot = k->slot;
  } else if (!ld.empty()) {
    for (auto &seg : machoSegments(ld)) {
      if (seg.name == "__TEXT")
        mh = seg.vmaddr;

      if (seg.name != "__PAGEZERO" && seg.vmsize && addr >= seg.vmaddr &&
          addr - seg.vmaddr < seg.vmsize) {
        d = &ld;
      }
    }

    slot = standinSlot;
  }

  if (!d)
    return false;

  out[0] = slotName(slot);
  out[1] = mh;
  out[2] = out[3] = 0;
  uint64_t sa, na;

  if (symbolNear(*d, slide, addr, sa, na)) {
    out[2] = na;
    out[3] = na ? sa : 0;
  }

  return true;
}
