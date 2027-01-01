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

#ifndef OSXCROSS_MACHO_RUN_MACHO_IMAGE_H
#define OSXCROSS_MACHO_RUN_MACHO_IMAGE_H

// Dyld-linked programs: the program, the dylibs it links and the C library
// image that stands in for libSystem. Rebases and binds go into one buffer per
// segment, symbols are found through hash tables built once.

#include <memory>
#include <unordered_set>
#include "macho/format.h"

// LC_LOAD_DYLIB, LC_LOAD_WEAK_DYLIB, LC_REEXPORT_DYLIB and
// LC_LOAD_UPWARD_DYLIB.
enum DepKind { DEP_LOAD, DEP_WEAK, DEP_REEXPORT, DEP_UPWARD };

// A segment command as it is mapped (SegInfo of macho/format.h has the
// sections).
struct SegCmd {
  std::string name;
  uint64_t vmaddr, vmsize, fileoff, filesize;
  int initprot;
};

// A dylib that an image links, by its install name.
struct Dep {
  std::string name;
  DepKind kind;
};

// A Mach-O image that dyld would load: the program or a dylib. The load
// commands are parsed here; the image is mapped and fixed up by DynLoader,
// which also owns it. No lock, like DynLoader.
class Image {
public:
  Image(const std::string &path, Bytes d, bool wide);

  bool isMain() const { return ftype == MhExecute; }

  bool arm64e() const { return cpu == CpuTypeArm64 && sub == CpuSubtypeArm64e; }

  // Name -> address (slid; bit 0 set for Thumb) of the external symbols this
  // image defines, built on first use.
  const SymMap &exports();

  // Address (slid; bit 0 set for Thumb) of the external symbol NAME this image
  // defines. 64 bit and arm64_32 images are searched in the export trie, 32-bit
  // ARM images (Thumb bit) through the map of all symbols (exports()).
  // A re-export entry of the trie (EXPORT_SYMBOL_FLAGS_REEXPORT) sets REEXPORT
  // instead of ADDR when REEXPORT is not null: the ordinal of the dependency
  // and the name there (that of the import when empty).
  struct Reexport {
    bool found = false;
    uint64_t ordinal = 0;
    std::string name;
  };
  bool trieFind(uint64_t node, size_t pos, const std::string &name,
                uint64_t &addr, bool &weak, int depth,
                Reexport *reexport = nullptr);
  bool findExport(const std::string &name, uint64_t &addr, bool &weak,
                  Reexport *reexport = nullptr);

  bool isWeakDef(const std::string &n) const { return weakDefs.count(n) != 0; }

  // The image is gone, but DynLoader keeps the object because its number is the
  // handle: give the file (a mapping and a descriptor) and the symbols back.
  void dropFile() {
    d = Bytes();
    exportList = SymMap();
    weakDefs.clear();
  }

  uint64_t segEnd() const; // highest address (as linked) of the mapped segments

  std::string path;
  std::string realPath; // without symbolic links, as dyld reports it
  Bytes d;
  bool wide;
  int w; // pointer size
  uint32_t cpu, ftype, flags, sub;
  bool thumb;
  std::vector<SegCmd> segs; // in the order of the load commands
  uint64_t base = 0;        // address of __TEXT as linked
  uint64_t slide = 0;
  std::string install;
  std::vector<Dep> deps;
  // Image, Standin, or nullptr for a weak dependency that is missing
  std::vector<Image *> depImages;
  std::vector<std::string> rpaths;
  bool hasInfo = false, hasChained = false;
  // LC_DYLD_INFO: offset and size of the rebase, bind, weak bind, lazy bind and
  // export data
  uint32_t info[10] = {0};
  uint32_t chained[2] = {0}; // LC_DYLD_CHAINED_FIXUPS: offset, size
  // export trie (LC_DYLD_INFO or LC_DYLD_EXPORTS_TRIE): offset, size
  uint32_t trie[2] = {0};
  bool hasEntryoff = false;
  uint64_t entryoff = 0;
  bool unixthread = false;
  // LC_UNIXTHREAD of an x86_64 image: the linked address of the start code
  uint64_t threadEntry = 0;
  bool hasSymtab = false;
  uint32_t symtab[4] = {0};
  bool hasDysymtab = false;
  // LC_DYSYMTAB: indirect symbols at 12 and 13, relocations from 14
  uint32_t dysymtab[18] = {0};
  Image *loader = nullptr; // the image that loaded this one
  bool depsLoaded = false;

  // At run time (dlopen, dlclose).

  // loaded at launch, with RTLD_NODELETE or with thread-local variables: never
  // unloaded
  bool pinned = false;
  int dlRefs = 0; // handles of dlopen not yet closed
  // searched by RTLD_DEFAULT and flat lookups (not RTLD_LOCAL)
  bool global = true;
  bool loaded = true;  // false once dlclose has unloaded it
  int slot = -1;       // its entry in mrun_images
  uint64_t handle = 0; // what dlopen returns for it
  // the address range it was placed in (dylibs)
  uint64_t mapLo = 0, mapSize = 0;
  uint64_t stubs = 0, stubSize = 0; // the area of Memory::patchText, 0: none

private:
  // The load commands at offset O, for the constructor. addSegment: whether it
  // is __TEXT. readLinkInfo: false when CMD describes no linking information.
  bool addSegment(uint64_t o);
  void addDylib(uint32_t cmd, uint64_t o);
  bool readLinkInfo(uint32_t cmd, uint64_t o);

  bool haveExports = false;
  SymMap exportList;
  std::unordered_set<std::string> weakDefs;
};

#endif // OSXCROSS_MACHO_RUN_MACHO_IMAGE_H
