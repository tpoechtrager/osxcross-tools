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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_MEMORY_ADDRESS_SPACE_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_MEMORY_ADDRESS_SPACE_H

// The mappings of the program as far as the loader keeps track of them. The
// memory itself belongs to the CPU backend (cpu/memory.h). See
// docs/development/loader/memory.md.
//
// The functions are in address-space.cpp (release, vm_allocate, vm_remap,
// shared memory, vfork), mmap.cpp, file-mappings.cpp and vm-region.cpp.

#include "syscalls/memory/address-ranges.h"
#include <cstdint>
#include <map>
#include <set>
#include <sys/stat.h>
#include <sys/types.h>
#include <vector>

class Descriptors;
class Machine;

// A program gets memory in three ways, and each has its own record: the areas
// of mmap, where the loader chooses the addresses; MAP_FIXED mappings outside
// of them; and the pages of vm_allocate and vm_remap. In addition there are
// notes on the mappings of files and of System V segments.
//
// Syscalls owns the one object. It has no lock of its own: the callers hold the
// lock of the loader. map() releases it while it reads a file into a new
// mapping.
//
// Addresses are those of the program. A range [a, e) does not include 'e'.
class AddressSpace {
public:
  AddressSpace(Machine &machine, Descriptors &descriptors)
      : machine(machine), descriptors(descriptors) {}

  // A 64-bit program for iOS and the other devices: the address space ends
  // where it ends on such a device (vm-region.cpp), and mmap stays below that.
  // Set before the first call of the program.
  bool deviceLayout = false;

  // The program may replace and unmap [a, e), which the loader has mapped
  // outside the areas of mmap (its main stack).
  void ownMapping(uint64_t a, uint64_t e) { farMaps[a] = e; }

  // ---- The calls on memory ----

  // mmap(addr, len, prot, flags, fd, off) with the flags of Darwin. Returns the
  // address or -errno of Darwin. 'low': below 4 GB (the thread stacks of 64-bit
  // programs).
  int64_t map(uint64_t addr, uint64_t len, int prot, int flags, int fd,
              uint64_t off, bool low);

  // munmap and vm_deallocate: the mappings of mmap and of vm_allocate in
  // [a, e). What is not mapped is skipped.
  void unmapRange(uint64_t a, uint64_t e);

  // Whether a MAP_SHARED mapping of a file or an attached System V segment
  // overlaps [a, e). 'readOnlyOnly': only one that may not be made writable,
  // because its descriptor was not open for writing or the segment is attached
  // with SHM_RDONLY.
  bool fileMapped(uint64_t a, uint64_t e, bool readOnlyOnly);

  // msync of the shared mappings of files in [start, end): the host writes
  // their pages back, with MS_ASYNC if 'async' and else with MS_SYNC.
  void sync(uint64_t start, uint64_t end, bool async);

  // vm_allocate of 'size' bytes (whole pages of the program) at an address that
  // this chooses and stores in 'addr'. False: there is no room
  // (KERN_NO_SPACE).
  bool allocate(uint64_t size, uint64_t &addr);

  // vm_remap: a copy of the 'size' bytes at 'src' appears at 'target', readable
  // and executable. 'overwrite' (VM_FLAGS_OVERWRITE) replaces what is there.
  // False: 'target' is not available (KERN_NO_SPACE). Throws
  // ProgramAddressFault when 'src' cannot be read.
  bool remap(uint64_t target, uint64_t size, uint64_t src, bool overwrite);

  // ---- System V shared memory ----

  // shmat of the segment 'id' of 'bytes' bytes: at 'addr' (SHM_RND rounds it
  // down), or at a free address of the area of mmap if 'addr' is 0. Returns the
  // address or -errno of Darwin.
  int64_t attachShm(int id, uint64_t addr, int flags, uint64_t bytes);

  // shmdt. Returns 0, or -EINVAL when no segment is attached at 'addr'.
  int64_t detachShm(uint64_t addr);

  // How often this process has the segment 'id' attached.
  uint64_t attachmentsOfShm(int id) const;

  // ---- Before the program changes a file ----
  //
  // On macOS, a private mapping does not show later changes of its file. The
  // calls that are about to change a file tell these, which copy what such a
  // mapping still takes from the file (file-mappings.cpp).

  // Whether beforeCut and beforeWriting have anything to do.
  bool hasPrivateMaps() const { return !privateMaps.empty(); }

  // The program is about to cut the file 'st' to 'size' bytes.
  void beforeCut(const struct stat &st, uint64_t size);

  // The program is about to open the file 'st' for writing. Larger mappings
  // follow the file, see mapPrivate.
  void beforeWriting(const struct stat &st);

  // ---- The address space as Mach sees it (vm-region.cpp) ----

  // The end of the address space that the program can map: 4 GB for 32-bit
  // programs; for 64-bit ones the smallest of the limits of the host, the CPU
  // runner and Darwin.
  uint64_t addressLimit();

  // The first region that ends above 'addr', with its protection. False: there
  // is none. vm-region.cpp says what counts as a region.
  bool vmRegion(uint64_t addr, uint64_t *start, uint64_t *end, int *prot);

  // ---- vfork ----
  //
  // The child of a vfork uses the memory of its parent but has its own
  // Syscalls. Its calls that change the mappings run in the parent, which has
  // the address ranges (process/fork.cpp).

  // no call of such a child is running
  static const int NoChildFile = -2;

  // While a call of the child runs in the parent: the descriptor in this
  // process of the file that mmap is to map instead of the one that the child
  // named, or -1 when the child has no such descriptor. NoChildFile ends it.
  void useChildFile(int fd) { childFile = fd; }

  // 'more' (may be negative) children use the memory of this process now.
  void share(int more);

  // In a child of fork: no other process uses its memory.
  void endSharing() { share(-sharing); }

  // The state of the areas, of vm_allocate, of MAP_FIXED, of the shared file
  // mappings and of System V segments as words, and back. A vfork child that
  // forks gets them from its parent (CpuHandler::saveRanges). Every container
  // is its number of entries and the entries; load() replaces what is there.
  // The private file mappings are not in the words: the parent calls
  // copyPrivateMaps first, and load() forgets its own.
  std::vector<uint64_t> save() const;
  void load(const std::vector<uint64_t> &words);

  // Copies what the private mappings still take from their files. The process
  // that a vfork child forks gets a copy of that memory, and not the notes that
  // a later cut of a file needs.
  void copyPrivateMaps();

private:
  // a MAP_SHARED mapping of a file, or an attached System V segment
  struct FileMap {
    uint64_t end;
    bool writable; // the descriptor was open for writing
  };

  // a mapping that still takes pages from its file
  struct PrivateMap {
    uint64_t end;
    dev_t dev; // the file
    ino_t ino;
  };

  // A private mapping up to this size keeps its contents when the program
  // itself changes the file.
  static const uint64_t KeptMax = 1 << 20;

  Machine &machine;
  Descriptors &descriptors; // for the files of mmap

  // ---- vm_allocate and MAP_FIXED ----

  std::set<uint64_t> vmPages; // page numbers of vm_allocate and vm_remap

  // ---- mmap ----

  // mmap below 4 GB, and for 64-bit programs above it. Set up by initMaps(),
  // because deviceLayout is not known before.
  AddrRanges lowMap, highMap;
  bool mapsReady = false;
  // MAP_FIXED outside the areas of mmap (start, end)
  std::map<uint64_t, uint64_t> farMaps;

  // ---- What is mapped there, all by start ----

  // the MAP_SHARED mappings of files and the System V segments
  std::map<uint64_t, FileMap> fileMaps;
  // those of Memory::mapPrivateFile
  std::map<uint64_t, PrivateMap> privateMaps;
  // the sizes of the attached System V segments
  std::map<uint64_t, uint64_t> shmMaps;
  std::map<uint64_t, int> shmIds; // and their ids

  // ---- vfork ----

  // children of vfork that use the memory of this process now
  int sharing = 0;
  // while there are any: vm_allocate starts at this page
  uint64_t vmFloor = 0;
  // See useChildFile. Of the thread of the loader that runs the call of the
  // child: it can give up the lock of the loader, and other threads map then.
  static thread_local int childFile;

  // Sets up lowMap and highMap once.
  void initMaps();
  // The pages of vm_allocate in [a, e).
  void releaseVm(uint64_t a, uint64_t e);
  // Drops the notes on the mappings in [a, e), which is about to be unmapped or
  // replaced.
  void forgetFileMaps(uint64_t a, uint64_t e);

  // ---- mmap.cpp ----

  // Cuts [addr, addr + size) of a MAP_FIXED mapping at the borders of the areas
  // of mmap. Calls 'inside(area, s, t)' for the parts in an area and
  // 'outside(s, t)' for the others, in the order of the addresses. The areas
  // must know their part, or a later mmap gets an address inside the mapping.
  template <class Inside, class Outside>
  void forFixedParts(uint64_t addr, uint64_t size, Inside inside,
                     Outside outside);
  // Checks the descriptor of a file mapping and sets 'st' and the access mode.
  // 'fd' becomes the descriptor to map (see useChildFile). 'writes': a shared
  // and writable mapping. Returns 0 or an errno of Darwin.
  int checkMappedFile(int &fd, bool writes, struct stat &st, int &mode) const;
  // Releases what a MAP_FIXED mapping replaces and takes its addresses in the
  // areas of mmap. False: something else is mapped there.
  bool takeFixed(uint64_t addr, uint64_t size);
  // Undoes that for the areas of mmap when the mapping failed. What it had
  // replaced stays unmapped.
  void giveBackFixed(uint64_t addr, uint64_t size);

  // ---- file-mappings.cpp ----

  // mmap(MAP_PRIVATE) of the file 'fd' ('st'), 'filebytes' bytes from 'off' on.
  // 'reserved': no other thread gets the range, so the lock can be released
  // while the file is read. False: the runner cannot map it.
  bool mapPrivate(uint64_t addr, uint64_t size, int prot, int fd, uint64_t off,
                  uint64_t filebytes, const struct stat &st, bool reserved);
  // Whether the program can write to the file 'st' now. With many descriptors,
  // it does not look at them all.
  bool mayWrite(const struct stat &st) const;
  // pread for a copy of a file. 'unlock': what is not in the page cache is read
  // without the lock of the loader, so that the other threads do not wait for
  // the disk.
  ssize_t readForCopy(int fd, uint8_t *buf, size_t n, uint64_t off,
                      bool unlock);

  // ---- vm-region.cpp ----

  // Darwin's end of the address space of a 64-bit program.
  uint64_t darwinMax();
  // Whether a MAP_FIXED mapping outside the areas of mmap holds 'a'.
  bool inFar(uint64_t a) const;
  // Whether a new MAP_FIXED mapping can be at [a, e): below the limit, and
  // nothing there but what it replaces (such mappings and memory of
  // vm_allocate) and what the runner can remove.
  bool farFree(uint64_t a, uint64_t e);
  // munmap of the MAP_FIXED mappings outside the areas of mmap in [a, e).
  void releaseFar(uint64_t a, uint64_t e);
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_MEMORY_ADDRESS_SPACE_H
