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

#include "macho/file.h"
#include "macho/load.h"
#include "support/path.h"
#include "macho/loader.h"
#include <algorithm>
#include <climits>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <sys/stat.h>
#include <unistd.h>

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

// ---- finding and mapping ----
std::string DynLoader::expand(const std::string &p, Image *img) {
  static const std::string LoaderPathPrefix = "@loader_path",
                           ExecutablePathPrefix = "@executable_path";

  if (p.compare(0, LoaderPathPrefix.size(), LoaderPathPrefix) == 0)
    return dirnameOf(img->realPath) + p.substr(LoaderPathPrefix.size());

  if (p.compare(0, ExecutablePathPrefix.size(), ExecutablePathPrefix) == 0)
    return dirnameOf(images[0]->realPath) +
           p.substr(ExecutablePathPrefix.size());

  return p;
}

static std::string baseName(const std::string &p) {
  size_t i = p.rfind('/');
  return i == std::string::npos ? p : p.substr(i + 1);
}

static std::vector<std::string> splitPath(const std::string &s) {
  std::vector<std::string> out;
  size_t i = 0;

  while (i <= s.size()) {
    size_t j = s.find(':', i);

    if (j == std::string::npos)
      j = s.size();

    if (j > i)
      out.push_back(s.substr(i, j - i));

    i = j + 1;
  }

  return out;
}

void DynLoader::setEnvironment(const std::vector<std::string> &env) {
  bool fallbackSet = false;

  for (auto &e : env) {
    if (e.compare(0, 18, "DYLD_LIBRARY_PATH=") == 0) {
      dyldLibraryPath = splitPath(e.substr(18));
    } else if (e.compare(0, 27, "DYLD_FALLBACK_LIBRARY_PATH=") == 0) {
      dyldFallbackPath = splitPath(e.substr(27));
      fallbackSet = true;
    }
  }

  // dyld's default when the variable is not set.
  if (!fallbackSet)
    dyldFallbackPath = {"/usr/local/lib", "/usr/lib"};
}

// Where dyld looks for the dylib NAME that IMG needs (or that IMG opens with
// dlopen): the leaf name in each directory of DYLD_LIBRARY_PATH, then the path
// itself (@rpath, @loader_path and @executable_path expanded), then the
// directories of --lib-dir and the runtime directory, then the leaf name in
// each directory of DYLD_FALLBACK_LIBRARY_PATH.
std::vector<std::string> DynLoader::candidates(const std::string &name,
                                               Image *img) {
  std::vector<std::string> out;
  auto starts = [&](const char *s) {
    return name.compare(0, strlen(s), s) == 0;
  };

  for (auto &dd : dyldLibraryPath)
    out.push_back(joinPath(dd, baseName(name)));

  if (starts("@rpath/")) {
    std::string rest = name.substr(7);
    std::unordered_set<Image *> seen;

    for (Image *k = img; k;
         // the rpaths of the image, then those of the images that loaded it
         k = k->loader) {
      seen.insert(k);

      for (auto &r : k->rpaths)
        out.push_back(joinPath(expand(r, k), rest));
    }

    // dlopen from a dylib that the program loaded with dlopen: the program's
    // rpaths come last.
    if (!images.empty() && !seen.count(images[0]))
      for (auto &r : images[0]->rpaths)
        out.push_back(joinPath(expand(r, images[0]), rest));

    for (auto &dd : libDirs)
      out.push_back(joinPath(dd, rest));
  } else if (starts("@loader_path/") || starts("@executable_path/")) {
    out.push_back(expand(name, img));

    for (auto &dd : libDirs)
      out.push_back(joinPath(dd, baseName(name)));
  } else {
    out.push_back(name);

    for (auto &dd : libDirs)
      out.push_back(joinPath(dd, baseName(name)));

    // /usr/lib/libc++.1.dylib and the like: the dylibs that build.sh puts into
    // the runtime directory. The frameworks that it stands in for (Foundation,
    // CoreFoundation, CoreAnalytics) are found by their file name too.
    if (starts("/usr/lib/") || starts("/System/Library/")) {
      out.push_back(joinPath(rtDir, baseName(name)));

      if (!rtFallbackDir.empty())
        out.push_back(joinPath(rtFallbackDir, baseName(name)));
    }
  }

  for (auto &dd : dyldFallbackPath) {
    std::string c = joinPath(dd, baseName(name));

    if (std::find(out.begin(), out.end(), c) == out.end())
      out.push_back(c);

    // /usr/lib of the guest is the runtime directory.
    if (dd == "/usr/lib" &&
        std::find(out.begin(), out.end(), joinPath(rtDir, baseName(name))) ==
            out.end()) {
      out.push_back(joinPath(rtDir, baseName(name)));
    }
  }

  return out;
}

static bool isFile(const std::string &p) {
  struct stat st;
  return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

Image *DynLoader::find(const std::string &name, Image *img, bool &found,
                       bool noload) {
  static const char *provided[] = {
      "/usr/lib/libSystem.B.dylib", "/usr/lib/libunwind.dylib",
      "/usr/lib/libiconv.2.dylib", "/usr/lib/libgcc_s.1.dylib",
      "@loader_path/libatomic.1.dylib"};
  found = true;

  // A runtime built with OPTLIBS=iconv has a libiconv of its own.
  bool ownIconv = name == "/usr/lib/libiconv.2.dylib" &&
                  isFile(joinPath(rtDir, "libiconv.2.dylib"));

  for (const char *p : provided)
    if (name == p && !ownIconv)
      return Standin;

  for (Image *k : images)
    if (k->install == name)
      return k;

  for (auto &c : candidates(name, img)) {
    if (isFile(c)) {
      std::string real = realPath(c);
      auto it = byPath.find(real);

      if (it != byPath.end())
        return it->second;

      if (noload)
        continue;

      return loadDylib(c, real, img);
    }
  }

  // The real libgcc_s is used when it is found; without it the stand-in serves.
  if (!noload && baseName(name).compare(0, 9, "libgcc_s.") == 0)
    return Standin;

  found = false;
  return nullptr;
}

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

// The option of the build that gives the runtime this dylib, for the message
// about a missing one.
static std::string buildOption(const std::string &name, bool armv6) {
  if (!armv6 && (name == "/usr/lib/libc++.1.dylib" ||
                 name == "/usr/lib/libc++abi.dylib")) {
    return "make rt LIBCXX=1";
  }

  if (name == "/usr/lib/libstdc++.6.dylib")
    return "make rt LIBSTDCXX=1 (if its platform has libstdc++)";

  return name == "/usr/lib/libz.1.dylib" ? "make rt ZLIB=1" : "";
}

static bool isGraphicalFramework(const std::string &name) {
  static const char *const Frameworks[] = {"AppKit",     "Cocoa",   "MetalKit",
                                           "QuartzCore", "SwiftUI", "UIKit",
                                           "WebKit"};
  return std::find(std::begin(Frameworks), std::end(Frameworks), name) !=
         std::end(Frameworks);
}

// A library or framework of the system that the runtime does not have.
static Fail missingSystemLibrary(const Image *img, const Image *program,
                                 const std::string &path,
                                 const std::string &rtDir) {
  const std::string name = baseName(path);
  const bool framework = path.find(".framework/") != std::string::npos;
  const std::string option = buildOption(path, program->sub == ARM_V6);

  Fail fail(EXIT_BAD_IMAGE,
            "\"" + baseName(img->path) + "\" needs a " +
                (framework ? "framework" : "library") + " that " +
                (option.empty() ? "macho-run does not provide"
                                : "the runtime was built without") +
                ": " + name);
  fail.details = "  program: " + program->path + "\n";

  if (img != program)
    fail.details += "  needed by: " + img->path + "\n";

  fail.details += "  library: " + path + "\n  runtime: " + rtDir + "\n";

  if (!option.empty()) {
    fail.details += "  Build the runtime with: " + option + "\n";
  } else if (framework && isGraphicalFramework(name)) {
    fail.details +=
        "  Programs with a graphical interface do not run in macho-run.\n";
  }

  return fail;
}

void DynLoader::loadDeps(Image *img) {
  if (img->depsLoaded)
    return;

  img->depsLoaded = true;

  for (auto &dep : img->deps) {
    bool found;
    Image *r = find(dep.name, img, found);

    if (!found) {
      if (dep.kind == DEP_WEAK) {
        r = nullptr;
      } else if (dep.name.compare(0, 9, "/usr/lib/") == 0 ||
                 dep.name.compare(0, 8, "/System/") == 0) {
        throw missingSystemLibrary(img, images[0], dep.name, rtDir);
      } else {
        std::string list;

        for (auto &c : candidates(dep.name, img))
          list += (list.empty() ? "" : ", ") + c;

        throw Fail(EXIT_BAD_IMAGE, img->path + ": needs " + dep.name +
                                       ", which was not found (searched " +
                                       (list.empty() ? "nowhere" : list) + ")");
      }
    }

    img->depImages.push_back(r);
  }

  for (size_t i = 0; i < img->depImages.size(); i++) {
    Image *r = img->depImages[i];

    if (r && r != Standin)
      loadDeps(r);
  }
}

// ---- symbols ----
bool DynLoader::search(Image *k, const std::string &name, uint64_t &addr,
                       bool &weak, std::unordered_set<Image *> *seen) {
  if (!k)
    return false;

  if (k == Standin) {
    auto it = syms.find(name);

    if (it == syms.end())
      return false;

    addr = it->second;
    weak = false;
    return true;
  }

  Image::Reexport rx;
  std::unordered_set<Image *> local;
  if (!seen)
    seen = &local;

  if (k->findExport(name, addr, weak, &rx)) {
    if (!rx.found)
      return true;

    // A re-export entry of the trie: the symbol (under its name there) of the
    // dependency ORDINAL.
    if (rx.ordinal < 1 || rx.ordinal > k->depImages.size())
      return false;

    seen->insert(k);
    return search(k->depImages[rx.ordinal - 1],
                  rx.name.empty() ? name : rx.name, addr, weak, seen);
  }

  seen->insert(k);

  for (size_t i = 0; i < k->deps.size() && i < k->depImages.size(); i++) {
    Image *di = k->depImages[i];

    if (k->deps[i].kind == DEP_REEXPORT && di && !seen->count(di) &&
        search(di, name, addr, weak, seen)) {
      return true;
    }
  }

  return false;
}

// The definition of the import, or the replacement that a dylib with
// __DATA,__interpose gives for it. The binds of that dylib itself keep the
// definition.
bool DynLoader::lookup(Image *img, int64_t ordinal, const std::string &name,
                       uint64_t &out) {
  if (!lookupDefinition(img, ordinal, name, out))
    return false;

  if (interposers.count(img) || img == interposing) {
    out = realDefinition(out);
  } else if (!interposed.empty()) {
    auto it = interposed.find(realDefinition(out));

    if (it != interposed.end())
      out = it->second;
  }

  return true;
}

// For a function of dyld/interposable.c of the C library: the definition that
// its pointer holds before interposing. An interposer binds to it, so that its
// own calls do not reach its replacement.
uint64_t DynLoader::realDefinition(uint64_t addr) {
  for (auto &f : libcInterposable)
    if (f.fn == addr)
      return f.real;

  return addr;
}

// ADDR, or its replacement when a dylib of the launch interposes it.
uint64_t DynLoader::interposedAddress(uint64_t addr) {
  auto it = interposed.find(realDefinition(addr));
  return it == interposed.end() ? addr : it->second;
}

// Flat lookup stops at the first definition. Weak lookup keeps searching
// for a strong definition, falling back to the first weak one in load order.
bool DynLoader::lookupDefinition(Image *img, int64_t ordinal,
                                 const std::string &name, uint64_t &out) {
  uint64_t a;
  bool weak;

  if (ordinal == SpecialOrdinal::FLAT_LOOKUP) {
    for (size_t i = 0; i <= images.size(); i++) {
      if (i < images.size() && !images[i]->global && images[i] != img)
        continue; // RTLD_LOCAL

      if (search(i < images.size() ? images[i] : Standin, name, a, weak)) {
        out = a;
        return true;
      }
    }

    return false;
  }

  if (ordinal == SpecialOrdinal::WEAK_LOOKUP) {
    bool first = false;

    for (size_t i = 0; i <= images.size(); i++) {
      if (search(i < images.size() ? images[i] : Standin, name, a, weak)) {
        if (!weak) {
          out = a;
          return true;
        }

        if (!first) {
          out = a;
          first = true;
        }
      }
    }

    return first;
  }

  Image *k;
  if (ordinal == SpecialOrdinal::SELF) {
    k = img;
  } else if (ordinal == SpecialOrdinal::MAIN_EXECUTABLE) {
    k = images[0];
  } else if (ordinal > 0 && (uint64_t)ordinal <= img->depImages.size()) {
    k = img->depImages[ordinal - 1];
  } else {
    throw Fail(EXIT_BAD_IMAGE, fmt("%s: import of %s from dylib ordinal %lld, "
                                   "but the image has %zu dependencies",
                                   img->path.c_str(), name.c_str(),
                                   (long long)ordinal, img->depImages.size()));
  }

  if (!search(k, name, a, weak))
    return false;

  out = a;
  return true;
}

// A weak dependency that was not found: its imports are bound to 0.
bool DynLoader::missingDylib(Image *img, int64_t ordinal) {
  return ordinal > 0 && (uint64_t)ordinal <= img->depImages.size() &&
         img->depImages[ordinal - 1] == nullptr;
}

// ---- the whole program ----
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
  pushWord(b, 2, 4);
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
