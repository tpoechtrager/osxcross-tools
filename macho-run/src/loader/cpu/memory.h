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

#ifndef OSXCROSS_MACHO_RUN_CPU_MEMORY_H
#define OSXCROSS_MACHO_RUN_CPU_MEMORY_H

// The memory of the program. Implemented by the CPU runners. The mapping of
// files and what happens when a file gets shorter are described in
// docs/development/loader/memory.md.

#include "guest/arch.h"
#include <atomic>
#include <map>
#include <mutex>

enum { MEM_R = 1, MEM_W = 2, MEM_X = 4, MEM_ALL = 7 };

// A pointer that the loader writes for an arm64e program. KEY: 0 IA, 1 IB, 2
// DA, 3 DB.
struct AuthPointer {
  uint64_t addr, value;
  uint16_t diversity;
  bool addressDiversity;
  uint8_t key;
};

// The kernel can use a huge page of x86_64 (and of ARM with pages of 4 KB) for
// a part of a memfd that is at the same place within one as the address where
// it is mapped.
const uint64_t HugePage = 2ull << 20;

// The base of Cpu, so owned with it. Addresses are those of the program; a
// function that returns bool says false when it cannot do what it says.
class Memory {
public:
  virtual ~Memory() {}

  // --- Mappings ---

  // Addresses and sizes are multiples of 4 KB. map fails when the range
  // overlaps a mapping.
  virtual bool map(uint64_t addr, uint64_t size, int prot) = 0;

  // map for mmap(MAP_SHARED | MAP_ANON): after a fork, parent and child have
  // the same pages. False when the runner cannot map it so.
  virtual bool mapShared(uint64_t, uint64_t, int) { return false; }

  // Whether another process can have the page of ADDR: a shared mapping, a file
  // that is mapped shared or a segment.
  virtual bool isShared(uint64_t) const { return false; }

  // Every byte of ADDR..ADDR+SIZE is mapped, whatever its protection.
  virtual bool covered(uint64_t addr, uint64_t size) const = 0;

  // The same, and the program may write there.
  virtual bool writable(uint64_t addr, uint64_t size) const = 0;

  virtual bool protect(uint64_t addr, uint64_t size, int prot) = 0;
  virtual bool unmap(uint64_t addr, uint64_t size) = 0;
  virtual bool read(uint64_t addr, void *buf, size_t n) = 0;
  virtual bool write(uint64_t addr, const void *buf, size_t n) = 0;

  // The result of a system call for memory that the program has named: false
  // when it may not write there. read and write do not look at the protection,
  // because the loader also changes memory that the program cannot write.
  virtual bool store(uint64_t addr, const void *buf, size_t n) {
    return writable(addr, n) && write(addr, buf, n);
  }

  // Map ADDR..ADDR+SIZE (read/write bytes of the file D, OFF bytes into D,
  // FILESIZE of them, zeros after them). The contents are a private copy:
  // nothing reaches the file. GUEST_WRITES: the program will write the range (a
  // runner that keeps the file pages apart from this process, as the native
  // one, then copies them). The default maps and writes; runners map the file.
  virtual bool mapFile(uint64_t addr, uint64_t size, int prot, const Bytes &d,
                       uint64_t off, uint64_t filesize, bool guestWrites);

  // map, with the N bytes at INIT as the contents and zeros after them.
  virtual bool mapCopy(uint64_t addr, uint64_t size, int prot,
                       const uint8_t *init, size_t n) {
    return map(addr, size, prot) && (!n || write(addr, init, n));
  }

  // mmap(MAP_SHARED) of the host file FD: ADDR..ADDR+SIZE shows the file from
  // OFF on. Writes of the program reach the file and the other mappings of it.
  // WRITABLE: FD is open for writing; else the program must not write the range
  // (the caller refuses PROT_WRITE). False when the runner cannot map it.
  //
  // The file may end inside of the range, and it can grow and get shorter: a
  // page that is behind its end faults, and read, write and system calls of the
  // host fail there. See coverTail for the last page.
  virtual bool mapHostFile(uint64_t, uint64_t, int, int, uint64_t, bool) {
    return false;
  }

  // Whether mapHostFile and mapPrivateFile can take a file from OFF on.
  virtual bool fileOffsetFits(uint64_t) const { return true; }

  // The same for MAP_PRIVATE: writes of the program do not reach the file. The
  // pages that it has not written show later changes of the file.
  virtual bool mapPrivateFile(uint64_t, uint64_t, int, int, uint64_t) {
    return false;
  }

  // shmat of the System V segment SHMID of SHMBYTES: ADDR..ADDR+SIZE shows the
  // segment and zeros after it. Unmap detaches it. False when the runner cannot
  // attach it.
  virtual bool mapShm(uint64_t, uint64_t, int, int, uint64_t, bool) {
    return false;
  }

  // --- Code of the program ---

  // [ADDR, ADDR + SIZE) holds code that is new: a section with instructions of
  // a loaded image, or memory that the program has flushed the instruction
  // cache for, mapped executable or made executable.
  virtual void codeAdded(uint64_t, uint64_t) {}

#if HAVE_DYNARMIC
  // [ADDR, ADDR + SIZE) is a segment with code of a loaded image, which is
  // mapped and has its final contents.
  virtual void imageLoaded(uint64_t, uint64_t) {}
#endif

  // --- Access from the loader ---

  // A pointer to the N bytes at ADDR in this process, valid until the range is
  // unmapped, or null when there is none (the caller then reads and writes
  // through read/write). WRITE: the caller will modify the bytes.
  virtual uint8_t *hostPtr(uint64_t, size_t, bool) { return nullptr; }

  // As hostPtr, for a host call without the lock of the loader
  // (unlocked): the memory stays mapped in this process until unpin,
  // also when another thread of the program unmaps it meanwhile. Null when the
  // caller has to copy.
  virtual uint8_t *pin(uint64_t, size_t, bool) { return nullptr; }

  virtual void unpin(uint8_t *, size_t) {}

  // The contents of ADDR..ADDR+SIZE are not needed: read zeros from now on, and
  // give the pages back to the host if the runner can. False when part of the
  // range is not mapped.
  virtual bool discard(uint64_t addr, uint64_t size);

  // --- The address space ---

  // The lowest address that can be mapped (the native runner: vm.mmap_min_addr
  // of the host).
  virtual uint64_t lowestAddress() const { return 0; }

  // Mappings end here at the latest (the native runner: its helper, for a
  // 32-bit program).
  virtual uint64_t highestAddress() const { return ~0ull; }

  // The first mapping that ends above ADDR, as [*START, *END) with its
  // protection. When a host process runs the program (--native), its own
  // mappings (the helper, its stack) count too. False when there is none above
  // ADDR.
  virtual bool region(uint64_t addr, uint64_t *start, uint64_t *end,
                      int *prot) {
    (void)addr, (void)start, (void)end, (void)prot;
    return false;
  }

  // The program maps memory over [START, END), a region that region() has
  // returned. When it is something that the runner has mapped and can do
  // without, the runner removes it. False when it has to stay.
  virtual bool vacate(uint64_t, uint64_t) { return false; }

  // --- Changes of code and pointers ---

  // The program or the loader has changed the code in [ADDR, ADDR + SIZE): a
  // runner that does not notice this itself drops its translation.
  virtual void codeChanged(uint64_t, uint64_t) {}

  // The size of the free area that patchText needs for SIZE bytes of text, a
  // multiple of 64 KB. 0: this runner does not change the text of the program.
  virtual uint64_t stubSize(uint64_t) const { return 0; }

  // The text ADDR..ADDR+SIZE of an image has its final protection, readable and
  // executable. The runner may replace instructions there that the CPU lacks,
  // where the program still has the pages of the file. STUBS..STUBS+STUBSIZE is
  // for the code that it adds: it must be free, and belongs to the runner until
  // unmap.
  virtual void patchText(uint64_t, uint64_t, uint64_t, uint64_t) {}

  // Write 8-byte pointers. A runner that checks the signatures of arm64e
  // pointers signs them.
  virtual void writeAuthPointers(const std::vector<AuthPointer> &pointers);

  // Whether the runner checks signatures (Cpu::enablePtrauth).
  virtual bool checksPointers() const { return false; }

  // The address in a pointer of the program that may be signed.
  virtual uint64_t stripPointer(uint64_t p) const { return p; }

  // --- Access that must work, and words and strings ---

  // The same, but a failure throws: ProgramAddressFault for an address of the
  // program that cannot be accessed.
  void mmapOrDie(uint64_t addr, uint64_t size, int prot);
  void mustRead(uint64_t addr, void *buf, size_t n);
  void mustWrite(uint64_t addr, const void *buf, size_t n);
  void mustStore(uint64_t addr, const void *buf, size_t n);
  Bytes readBytes(uint64_t addr, size_t n);

  void writeBytes(uint64_t addr, const Bytes &b) {
    mustWrite(addr, b.data(), b.size());
  }

  // The page size of the program, which can be a multiple of that of the host.
  uint64_t programPage = 4096;

  // --- Files that are mapped and can get shorter ---

  // The page of the host at ADDR belongs to a mapped file, and its access has
  // failed. When the file ends in the page of the program around it, the
  // program sees zeros behind the end: maps them there and returns true. False
  // when the file ends before the page of the program. Sets 'changed' when this
  // call mapped zeros: the pages can also be there already.
  bool coverTail(uint64_t addr, bool *changed = nullptr);

  // The file of the mapPrivateFile mapping [ADDR, ADDR + SIZE) becomes shorter:
  // the mapping keeps its contents, as on macOS.
  virtual void keepContents(uint64_t, uint64_t) {}

  // The program has made a file shorter.
  virtual void filesCut() {}

  // Before a system call: shows the pages that coverTail has covered when the
  // file has grown.
  void checkTails();

  // [ADDR, END) is unmapped.
  void forgetTails(uint64_t addr, uint64_t end);

  uint64_t readWord(uint64_t addr, int n); // n = 4 or 8 bytes
  void writeWord(uint64_t addr, uint64_t v, int n);
  std::string cstring(uint64_t addr, size_t max = 4096); // cut after max bytes
  // the same as a path of the host (hostPath)
  std::string path(uint64_t addr);

protected:
  // For coverTail: a page of the host in a mapped file.
  virtual bool fileHasPage(uint64_t) { return false; }

  // Maps zeros over a part of a mapped file, and the file again. showFile fails
  // when the file does not have ADDR.
  virtual bool putZeros(uint64_t, uint64_t) { return false; }

  virtual bool showFile(uint64_t, uint64_t) { return false; }

  // An access to [ADDR, ADDR + N) of a mapped file has failed. True when it can
  // be repeated: nothing in it is behind the end of the file, except what
  // coverTail has covered now.
  bool coverRange(uint64_t addr, uint64_t n);

  // Copies between BUF and P, the memory of ADDR in this process, which is of a
  // mapped file.
  bool copyFile(uint64_t addr, uint8_t *p, void *buf, size_t n, bool write);

  // Linux allows a process vm.max_map_count mappings. NativeCpu and DynarmicCpu
  // need one for every range of pages with the same protection.
  static size_t hostMappings();
  static void tooManyMappings(); // a warning, once

private:
  // threads of dynarmic call coverTail at the same time
  std::mutex tailLock;
  // start and end of what coverTail has covered in shared mappings
  std::map<uint64_t, uint64_t> tails;
  std::atomic<bool> hasTails{false};
};

#endif // OSXCROSS_MACHO_RUN_CPU_MEMORY_H
