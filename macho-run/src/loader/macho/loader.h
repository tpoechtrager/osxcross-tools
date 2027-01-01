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

#ifndef OSXCROSS_MACHO_RUN_MACHO_LOADER_H
#define OSXCROSS_MACHO_RUN_MACHO_LOADER_H

// DynLoader, which does the work of dyld for a dyld-linked program, and the
// tables of the C library that describe the images. See
// docs/development/loader/images.md.

#include "image.h"
#include <array>
#include <set>

// Positive ordinals index LC_LOAD_DYLIB commands, starting at one.
enum SpecialOrdinal : int64_t {
  SELF = 0,
  MAIN_EXECUTABLE = -1,
  FLAT_LOOKUP = -2,
  WEAK_LOOKUP = -3
};

// The type of a bind or rebase: BIND_TYPE_POINTER and REBASE_TYPE_POINTER.
enum FixupType { POINTER_FIXUP = 1 };

// The C library image in the list of dependencies of an image: a sentinel,
// never dereferenced.
extern Image *const Standin;

// What dyld does for a dyld-linked program: finds and maps the dylibs, binds
// and rebases, and serves dlopen and friends while the program runs. Owned by
// Machine. It has no lock of its own: before the run one thread uses it, then
// the thread of the loader that handles a system call of the program (with real
// threads under the lock of the loader).
//
// The methods are in loader.cpp (the program as a whole), search-path.cpp,
// dylibs.cpp, symbols.cpp, binding.cpp, chained-fixups.cpp, rebase.cpp,
// relocations.cpp, dlfcn.cpp, runtime.cpp (the tables of the C library) and
// thread-register.cpp.
class DynLoader {
public:
  DynLoader(Memory &mem, const SymMap &syms, const ArchInfo &arch,
            const CpuModel &model, const std::vector<std::string> &libDirs,
            const std::string &rtDir);
  // DYLD_LIBRARY_PATH and DYLD_FALLBACK_LIBRARY_PATH of ENV, the environment
  // that the program starts with (NAME=value). Call before load.
  void setEnvironment(const std::vector<std::string> &env);
  // Map the program D with its dylibs.
  void load(const Bytes &d, const std::string &path);
  // Bind everything. Returns the address of main, or with startsLikeKernel that
  // of the start code of the program, which wants the stack that the kernel
  // lays out.
  uint64_t bind();
  bool startsLikeKernel = false;
  // The first image that is not for arm64e, or null.
  const Image *notArm64e() const;
  // Whether an image other than the program is for arm64e.
  bool hasArm64eDylib() const;
  // An arm64 program: whether dlopen can load arm64e images. Their pointers are
  // unsigned, so the CPU must not authenticate.
  void allowArm64e(bool allowed) { arm64eAllowed = allowed; }
  // An x86_64 program: whether its dylibs give their x86_64h slice. Call before
  // load.
  void preferHaswell(bool prefer) { haswell = prefer; }
  // NOTE says which runtime is missing when that of another platform is used:
  // the message about undefined symbols names it as the probable cause.
  void setMissingRuntime(const std::string &note) { missingRuntime = note; }
  // Another runtime directory, whose dylibs serve when that of the variant
  // lacks one.
  void setFallbackDir(const std::string &dir) { rtFallbackDir = dir; }

  // Write the tables of the runtime (macho-runtime/crt/mod-init.c,
  // macho-runtime/dyld/dyld-images.c, macho-runtime/tls/tlv.c) into the memory
  // of the program. LD is the image of the C library, LSYMS its symbols.
  void publish(const Bytes &ld, const SymMap &lsyms);

  // The dyld functions of the running program (dlopen and friends,
  // macho/dlfcn.cpp, called through Call::DYLD). Handles are (index in owned +
  // 1) << 4. On failure they return 0 and set ERR. dlopen: the handle; INITS
  // gets the initializer ranges of every new image (5 words each, as in
  // mrun_dep_init, the last one the mach header), dependencies first.
  // With PREFLIGHT (dlopen_preflight) nothing stays loaded, and the result only
  // tells whether it would be zero.
  uint64_t dlopen(const std::string &path, uint64_t mode, uint64_t caller,
                  std::vector<std::array<uint64_t, 5>> &inits, std::string &err,
                  bool preflight = false);
  uint64_t dlsym(uint64_t handle, const std::string &name, uint64_t caller,
                 std::string &err);
  // Whether ADDR is in a section with instructions of an image or of the C
  // library.
  bool isCode(uint64_t addr);
  // dlclose: false for an invalid handle. GONE gets the images that are no
  // longer used (mach header, end, __mod_term_func address and count, slide);
  // they stay mapped until unloadPending.
  bool dlclose(uint64_t handle, std::vector<std::array<uint64_t, 5>> &gone,
               std::string &err);
  void unloadPending();
  // dladdr: the image and the nearest symbol at or below ADDR: out = file name
  // (address of the name in mrun_images), mach header, symbol name (its address
  // in the program, without the underscore) and symbol address. False when no
  // image holds ADDR.
  bool dladdr(uint64_t addr, uint64_t out[4]);

  // The program and the dylibs, in load order, also those that dlclose has
  // unloaded (Image::loaded).
  const std::vector<Image *> &imageList() const { return images; }

private:
  Memory &mem;
  SymMap syms;
  bool wide;
  int want;
  std::vector<std::string> libDirs;
  // the runtime directory of the variant: the dylibs that stand in for /usr/lib
  std::string rtDir;
  std::string rtFallbackDir;
  std::string missingRuntime;
  uint64_t page;
  bool arm64eAllowed = true;
  bool haswell = false;
  uint64_t mainAddress = 0; // of _main, for a program without LC_MAIN
  std::vector<std::unique_ptr<Image>> owned;
  // the program first, then the dylibs in the order they were loaded
  std::vector<Image *> images;
  uint64_t nextBase;
  std::unordered_map<std::string, Image *> byPath;
  // DYLD_LIBRARY_PATH and DYLD_FALLBACK_LIBRARY_PATH
  std::vector<std::string> dyldLibraryPath, dyldFallbackPath;
  // After publish: the C library image, the entries of mrun_images (nullptr for
  // the C library at standinSlot and for a free entry) and the next free entry
  // of mrun_tls_info.
  Bytes ld;
  SymMap lsyms;
  std::vector<Image *> slots;
  int standinSlot = -1;
  int tlsNext = 0;
  // address ranges of unloaded dylibs
  std::vector<std::pair<uint64_t, uint64_t>> freeRanges;
  // unloaded by dlclose, still mapped
  std::vector<Image *> pending;
  // __DATA,__interpose of the dylibs loaded at launch: the address of a
  // function -> that of its replacement, for the binds of every other image.
  std::unordered_map<uint64_t, uint64_t> interposed;
  std::unordered_set<Image *> interposers;
  // the interposer that readInterposing is fixing up
  Image *interposing = nullptr;
  // The functions of the C library that its own calls reach through a pointer
  // (macho-runtime/dyld/interposable.c): the address of NAME, of mrun_real_NAME
  // and of the pointer mrun_interpose_NAME.
  struct LibcInterposable {
    uint64_t fn, real, ptr;
  };
  std::vector<LibcInterposable> libcInterposable;
  // of the image that fix is working on, written at its end
  std::vector<AuthPointer> signedSlots;
  // dlopen looks for its image: a bundle is fine (not as a dependency)
  bool openingBundle = false;

  // --- Finding dylibs (search-path.cpp) ---

  // P with @loader_path (of IMG) or @executable_path replaced.
  std::string expand(const std::string &p, Image *img);
  // The paths where the dylib NAME that IMG needs is looked for, in order.
  std::vector<std::string> candidates(const std::string &name, Image *img);
  // The image for NAME, loaded if needed; Standin for the C library. FOUND:
  // false when there is none. NOLOAD: only an image that is loaded already.
  Image *find(const std::string &name, Image *img, bool &found,
              bool noload = false);
  // Finds and loads the dependencies of IMG, and theirs.
  void loadDeps(Image *img);

  // --- One dylib (dylibs.cpp, thread-register.cpp) ---

  // Reads, checks and maps the dylib at PATH (REAL without symbolic links),
  // which LOADER needs.
  Image *loadDylib(const std::string &path, const std::string &real,
                   Image *loader);
  // An address for SIZE bytes of a dylib.
  uint64_t place(uint64_t size);
  // Maps the segments of IMG, writable until the fixups are done.
  void map(Image *img);
  // Patches the code of an arm64 image that reads TPIDRRO_EL0.
  void redirectThreadRegister(Image *img);

  // --- Symbols (symbols.cpp) ---

  // The export NAME of K or of what it re-exports. SEEN: the images that were
  // searched already.
  bool search(Image *k, const std::string &name, uint64_t &addr, bool &weak,
              std::unordered_set<Image *> *seen = nullptr);
  // The address that an import of IMG from dylib ORDINAL binds to, interposing
  // included; false when there is no definition.
  bool lookup(Image *img, int64_t ordinal, const std::string &name,
              uint64_t &out);
  // lookup() without interposing.
  bool lookupDefinition(Image *img, int64_t ordinal, const std::string &name,
                        uint64_t &out);
  uint64_t realDefinition(uint64_t addr);
  uint64_t interposedAddress(uint64_t addr);
  // Whether ORDINAL of IMG is a weak dependency that was not found.
  bool missingDylib(Image *img, int64_t ordinal);

  // --- The program (loader.cpp) ---

  std::vector<Image *> initOrder();
  // Reads __interpose of IMG, after fixing it up.
  void readInterposing(Image *img);
  // Maps the page that stands for the image of dyld.
  void mapDyldHeader();

  // --- Fixups (binding.cpp) ---

  // Rebases and binds IMG, by whichever of the three ways it has.
  void fix(Image *img);
  // The opcodes of LC_DYLD_INFO.
  void classicFixups(Image *img);
  // A chain of BIND_OPCODE_THREADED from offset OFF of segment SEGI.
  void threadedFixups(Image *img, uint64_t segi, uint64_t off,
                      const std::vector<uint64_t> &targets);
  // Fails for the imports MISSING of IMG.
  void undefined(Image *img, const std::vector<std::string> &missing);
  // Reads and writes N bytes of the program at ADDR.
  uint64_t rd(Image *img, uint64_t addr, int n);
  void wr(Image *img, uint64_t addr, uint64_t v, int n);
  // The address of SIZE bytes at offset OFF of segment SEGI; fails outside.
  uint64_t segAddr(Image *img, uint64_t segi, uint64_t off, int size);
  // The rebase opcodes (rebase.cpp).
  void rebase(Image *img, uint64_t off, uint64_t size);

  // --- Chained fixups (chained-fixups.cpp) ---

  struct ChainedTarget;  // what an import binds to
  struct ChainedSegment; // the chains of a segment and their format
  struct ChainedPage;    // a page and the pointer to it, if there is one
  void chainedFixups(Image *img);
  // The imports of the image, looked up; fails if one is missing.
  std::vector<ChainedTarget> chainedImports(Image *img);
  // The chains of segment SI; INFO: its dyld_chained_starts_in_segment.
  void chainedSegment(Image *img, uint64_t info, uint32_t si,
                      const std::vector<ChainedTarget> &targets);
  // The chain that starts at offset CS of the page AT.
  void chain(Image *img, const ChainedSegment &seg, const ChainedPage &at,
             uint16_t cs, const std::vector<ChainedTarget> &targets);

  // --- Relocations (relocations.cpp) ---

  void relocationFixups(Image *img);
  // The address of the undefined symbol SYM; records it in MISSING if needed.
  bool classicSymbol(Image *img, uint32_t sym, uint64_t &out,
                     std::vector<std::string> &missing);
  // The local relocations; returns the addresses that they have rebased.
  std::set<uint64_t> localRelocations(Image *img, uint64_t base);
  // The symbol pointers and jump tables of the indirect symbol table.
  void indirectSymbols(Image *img, const std::set<uint64_t> &rebased,
                       std::vector<std::string> &missing);
  void externalRelocations(Image *img, uint64_t base,
                           std::vector<std::string> &missing);

  // --- dlopen and friends (dlfcn.cpp) ---

  // what dlopen has to undo when it fails
  struct LoadMark {
    size_t images, owned;
    uint64_t nextBase;
    std::vector<std::pair<uint64_t, uint64_t>> freeRanges;
  };
  void discardSince(const LoadMark &mark);
  // Fixups and protections of the images from index FIRST on.
  void finishImages(size_t first);
  // Enters the images from index FIRST on into the tables of the runtime.
  void publishImages(size_t first, uint64_t mode);
  // The images of ONLY that ROOT needs, dependencies first.
  std::vector<Image *> initOrderOf(Image *root,
                                   const std::unordered_set<Image *> &only);
  Image *imageAt(uint64_t addr);
  // The image of a handle of dlopen, or null.
  Image *fromHandle(uint64_t handle);
  bool searchFrom(const std::vector<Image *> &order, const std::string &name,
                  uint64_t &addr);
  // The symbol of D at or below ADDR, for dladdr.
  bool symbolNear(const Bytes &d, uint64_t slide, uint64_t addr,
                  uint64_t &symAddr, uint64_t &nameAddr);

  // --- The tables of the C library (runtime.cpp) ---

  // Entry K of mrun_images, from slots.
  void writeSlot(size_t k);
  // The thread-local variables of IMG, for mrun_tls_info.
  void writeTls(Image *img);
  // The initializer ranges of IMG, as in mrun_dep_init.
  std::array<uint64_t, 5> initEntry(Image *img);
  // The address of the name in entry SLOT of mrun_images.
  uint64_t slotName(int slot);
};

// Tell the runtime (mrun_tls_info, mrun_images) about an image; used for the C
// library image and static programs.
bool setTls(Memory &mem, const Bytes &d, const SymMap &syms, int idx = 0,
            uint64_t slide = 0);
// Enters an image into mrun_images, from where the unwinder takes its
// __eh_frame and __unwind_info.
void setUnwind(Memory &mem, const Bytes &d, const SymMap &syms, int idx,
               const std::string &path);

#endif // OSXCROSS_MACHO_RUN_MACHO_LOADER_H
