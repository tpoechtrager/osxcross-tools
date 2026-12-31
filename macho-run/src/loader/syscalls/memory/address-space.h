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

#include "syscalls/memory/address-ranges.h"
#include <cstdint>
#include <map>
#include <set>
#include <sys/stat.h>
#include <sys/types.h>
#include <vector>

class Descriptors;
class Machine;

class AddressSpace {
public:
  AddressSpace(Machine &machine, Descriptors &descriptors)
      : machine(machine), descriptors(descriptors) {}

  // A 64-bit program for iOS and the other devices: the address space ends
  // where it ends on such a device (vm-region.cpp), and mmap stays below that.
  bool deviceLayout = false;
  // The program may replace and unmap [a, e), which the loader has mapped
  // outside the areas of mmap (memory-calls.cpp).
  void ownMapping(uint64_t a, uint64_t e) { farMaps[a] = e; }

  // mmap with the flags of Darwin. Returns the address or -errno.
  int64_t map(uint64_t addr, uint64_t len, int prot, int flags, int fd,
              uint64_t off, bool low);
  void unmapRange(uint64_t a, uint64_t e);
  bool fileMapped(uint64_t a, uint64_t e, bool readOnlyOnly);
  void sync(uint64_t start, uint64_t end, bool async);
  bool allocate(uint64_t size, uint64_t &addr);
  bool remap(uint64_t target, uint64_t size, uint64_t src, bool overwrite);

  // Maps the System V segment 'id' of 'bytes' bytes for shmat. Returns the
  // address or -errno.
  int64_t attachShm(int id, uint64_t addr, int flags, uint64_t bytes);
  int64_t detachShm(uint64_t addr);
  uint64_t attachmentsOfShm(int id) const;

  // Before the program changes a file (file-mappings.cpp).
  bool hasPrivateMaps() const { return !privateMaps.empty(); }
  void beforeCut(const struct stat &st, uint64_t size);
  void beforeWriting(const struct stat &st);

  // vm-region.cpp: the address space as the Mach VM calls of Darwin see it
  uint64_t addressLimit();
  bool vmRegion(uint64_t addr, uint64_t *start, uint64_t *end, int *prot);

  // vfork (vfork.cpp)
  static const int NoChildFile = -2;
  void useChildFile(int fd) { childFile = fd; }
  void share(int more);
  void endSharing() { share(-sharing); }
  std::vector<uint64_t> save() const;
  void load(const std::vector<uint64_t> &words);

private:
  struct FileMap {
    uint64_t end;
    bool writable; // the descriptor was open for writing
  };

  struct PrivateMap {
    uint64_t end;
    dev_t dev;
    ino_t ino;
  };

  // A private mapping up to this size keeps its contents when the program
  // itself changes the file.
  static const uint64_t KeptMax = 1 << 20;

  Machine &machine;
  Descriptors &descriptors;
  std::set<uint64_t> vmPages; // page numbers of vm_allocate and vm_remap
  // mmap below 4 GB, and for 64-bit guests above it (memory-calls.cpp)
  AddrRanges lowMap, highMap;
  bool mapsReady = false;
  // MAP_FIXED outside the areas of mmap (start, end; vm-region.cpp)
  std::map<uint64_t, uint64_t> farMaps;
  // the MAP_SHARED mappings of files, by start
  std::map<uint64_t, FileMap> fileMaps;
  // those of Memory::mapPrivateFile, by start
  std::map<uint64_t, PrivateMap> privateMaps;
  // the sizes of the attached System V segments, by address
  std::map<uint64_t, uint64_t> shmMaps;
  std::map<uint64_t, int> shmIds; // and their ids
  // children of vfork that use the memory of this process now
  int sharing = 0;
  // while there are any: vm_allocate starts at this page
  uint64_t vmFloor = 0;
  // while a call of the child of a vfork runs: the file to map, or -1
  int childFile = NoChildFile;

  void initMaps();
  void releaseVm(uint64_t a, uint64_t e);
  void forgetFileMaps(uint64_t a, uint64_t e);

  // mmap.cpp
  template <class Inside, class Outside>
  void forFixedParts(uint64_t addr, uint64_t size, Inside inside,
                     Outside outside);
  int checkMappedFile(int &fd, bool writes, struct stat &st, int &mode) const;
  bool takeFixed(uint64_t addr, uint64_t size);
  void giveBackFixed(uint64_t addr, uint64_t size);

  // file-mappings.cpp
  bool mapPrivate(uint64_t addr, uint64_t size, int prot, int fd, uint64_t off,
                  uint64_t filebytes, const struct stat &st, bool reserved);
  bool mayWrite(const struct stat &st) const;
  ssize_t readForCopy(int fd, uint8_t *buf, size_t n, uint64_t off,
                      bool unlock);

  // vm-region.cpp
  uint64_t darwinMax();
  bool inFar(uint64_t a) const;
  bool farFree(uint64_t a, uint64_t e);
  void releaseFar(uint64_t a, uint64_t e);
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_MEMORY_ADDRESS_SPACE_H
