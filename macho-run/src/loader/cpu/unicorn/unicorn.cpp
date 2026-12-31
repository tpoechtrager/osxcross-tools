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

#include "alignment.h"
#include "lse-minmax.h"
#include "ptrauth.h"
#include "unicorn-api.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/shm.h>
#include <map>
#include <tuple>
#include <memory>
#include <unicorn/unicorn.h>
#include <unicorn/arm.h>
#include <unicorn/x86.h>
#include "cpu/cpu.h"
#include "support/bus-guard.h"

#ifndef MAP_NORESERVE // FreeBSD reserves no swap for anonymous memory
#define MAP_NORESERVE 0
#endif

namespace {

const UcApi *ucf; // set by makeUnicornCpu before the first use

// Fault table of Unicorn errors.
bool faultFor(uc_err e, Fault &f) {
  struct {
    uc_err e;
    int code;
    const char *text;
  } t[] = {
      {UC_ERR_INSN_INVALID, EXIT_UNDEFINED, "undefined instruction"},
      {UC_ERR_READ_UNMAPPED, EXIT_READ_FAULT, "read from unmapped memory"},
      {UC_ERR_WRITE_UNMAPPED, EXIT_WRITE_FAULT, "write to unmapped memory"},
      {UC_ERR_FETCH_UNMAPPED, EXIT_FETCH_FAULT,
       "instruction fetch from unmapped memory"},
      {UC_ERR_READ_PROT, EXIT_PROT_FAULT, "read from protected memory"},
      {UC_ERR_WRITE_PROT, EXIT_PROT_FAULT, "write to read-only memory"},
      {UC_ERR_FETCH_PROT, EXIT_PROT_FAULT,
       "instruction fetch from non-executable memory"},
      {UC_ERR_READ_UNALIGNED, EXIT_ALIGN_FAULT, "unaligned read"},
      {UC_ERR_WRITE_UNALIGNED, EXIT_ALIGN_FAULT, "unaligned write"},
      {UC_ERR_FETCH_UNALIGNED, EXIT_ALIGN_FAULT, "unaligned instruction fetch"},
      {UC_ERR_EXCEPTION, EXIT_OTHER_EXCEPTION, "CPU exception"},
  };

  for (auto &x : t) {
    if (x.e == e) {
      f.code = x.code;
      f.text = x.text;

      // The signal of Darwin: an unmapped address is SIGSEGV (SEGV_MAPERR), a
      // protected one SIGBUS (BUS_ADRERR), as xnu maps KERN_INVALID_ADDRESS and
      // KERN_PROTECTION_FAILURE.
      if (e == UC_ERR_INSN_INVALID) {
        f.sig = 4; // SIGILL, ILL_ILLOPC
        f.sigCode = 1;
      } else if (e == UC_ERR_READ_UNMAPPED || e == UC_ERR_WRITE_UNMAPPED ||
                 e == UC_ERR_FETCH_UNMAPPED) {
        f.sig = 11;
        f.sigCode = 1;
      } else if (e == UC_ERR_READ_PROT || e == UC_ERR_WRITE_PROT ||
                 e == UC_ERR_FETCH_PROT) {
        f.sig = 10;
        f.sigCode = 2;
      }

      return true;
    }
  }

  f.code = EXIT_INTERNAL;
  f.text = std::string("emulator error: ") + ucf->strerror(e);
  return false;
}

// The i386 thread state of Darwin (Cpu::threadState).
const int I386State[16] = {
    UC_X86_REG_EAX, UC_X86_REG_EBX,    UC_X86_REG_ECX, UC_X86_REG_EDX,
    UC_X86_REG_EDI, UC_X86_REG_ESI,    UC_X86_REG_EBP, UC_X86_REG_ESP,
    UC_X86_REG_SS,  UC_X86_REG_EFLAGS, UC_X86_REG_EIP, UC_X86_REG_CS,
    UC_X86_REG_DS,  UC_X86_REG_ES,     UC_X86_REG_FS,  UC_X86_REG_GS};

class UnicornCpu;
UnicornCpu *busCpu; // whose files the handler of SIGBUS looks at

class UnicornCpu : public Cpu {
public:
  UnicornCpu(ArchKind a, const CpuOptions &o, CpuHandler *h)
      : arch(a), opts(o), handler(h) {
    uc_err e;

    switch (a) {
    case ARCH_ARM64:
    case ARCH_ARM64_32:
      e = ucf->open(UC_ARCH_ARM64, UC_MODE_ARM, &uc);
      break;

    case ARCH_ARM32:
      e = ucf->open(UC_ARCH_ARM, UC_MODE_ARM, &uc);
      break;

    case ARCH_I386:
      e = ucf->open(UC_ARCH_X86, UC_MODE_32, &uc);
      break;

    default:
      e = ucf->open(UC_ARCH_X86, UC_MODE_64, &uc);
      break;
    }

    if (e != UC_ERR_OK) {
      throw Fail(EXIT_INTERNAL,
                 std::string("internal error: ") + ucf->strerror(e));
    }

    setModel(o.model);
    addHooks();

    if (a == ARCH_ARM64 || a == ARCH_ARM64_32)
      minMax.reset(new SignedMinMaxFix(*ucf, uc, *this));
  }

  ~UnicornCpu() {
    if (timerState && timerState->pid == getpid()) {
      std::lock_guard<std::mutex> lk(timerState->mu);
      timerState->quit = true;
      timerState->cv.notify_one();
    }

    ucf->close(uc);
  }

  static uint64_t hostPage() {
    static const uint64_t Page = (uint64_t)sysconf(_SC_PAGESIZE);
    return Page;
  }

  // The loader keeps the mappings of the program itself, in memory of its own,
  // and Unicorn gets them as regions (uc_mem_map_ptr). QEMU can only have about
  // 1024 regions for ARM and 4096 for x86, and aborts with more. So the regions
  // are a cache of the mappings: a mapping becomes a region when it is made,
  // but when there are too many, old regions go, and onInvalid brings them back
  // when the program touches them.
  //
  // The guest works with 4 KB pages, the host may have larger ones: P need not
  // be host page aligned, and several ranges can share a host page.
  struct Range {
    uint64_t end;
    int prot;
    uint8_t *p;    // the host memory of the start
    bool shared;   // with other processes
    bool readOnly; // the host pages cannot be written
    bool shm;      // a System V segment starts at P
    bool plain;    // anonymous and private
    uint32_t file; // the number of the mmap of a file, 0: none

    bool sameKind(const Range &o) const {
      return prot == o.prot && shared == o.shared && readOnly == o.readOnly &&
             plain == o.plain && !shm && !o.shm && file == o.file;
    }
  };

  typedef std::map<uint64_t, Range> Ranges;

  // A region of Unicorn: a part of one range.
  struct Piece {
    uint64_t end;
    // the number of the region, in the order in which they were made
    uint64_t age;
  };

  // Of a range of LazyMap bytes or more (the shadow memory of AddressSanitizer:
  // terabytes) Unicorn gets only pieces of at most LazyPiece bytes, when the
  // program touches them: uc_mem_unmap and a split of a region (mprotect or
  // munmap of a part, MAP_FIXED over a part) take time in proportion to the
  // size of the region, about 15 s per terabyte, and AddressSanitizer maps
  // parts of its reservations again and again.
  static const uint64_t LazyMap = 1ull << 32;
  static const uint64_t LazyPiece = 1ull << 26;
  Ranges ranges;
  std::map<uint64_t, Piece> pieces;
  uint64_t pieceCount = 0; // the age of the next one
  uint32_t fileCount = 0;  // the mmaps of files so far

  // Less than QEMU allows: the time to make a region grows with the square of
  // their number, from 0.1 ms with 300 to 2 ms with 900.
  static const size_t MaxPieces = 600;

  Ranges::iterator rangeAt(uint64_t a) {
    auto it = ranges.upper_bound(a);

    if (it == ranges.begin() || a >= (--it)->second.end)
      return ranges.end();

    return it;
  }

  Ranges::const_iterator rangeAt(uint64_t a) const {
    return const_cast<UnicornCpu *>(this)->rangeAt(a);
  }

  // Every byte of [A, A + N) is mapped.
  bool covered(uint64_t a, uint64_t n) const override {
    const uint64_t e = a + n;

    if (e < a)
      return false;

    for (auto it = rangeAt(a); a < e; ++it) {
      if (it == ranges.end() || it->first > a)
        return false;

      a = it->second.end;
    }

    return true;
  }

  bool writable(uint64_t a, uint64_t n) const override {
    if (!covered(a, n))
      return false;

    for (auto it = rangeAt(a); n && it != ranges.end() && it->first < a + n;
         ++it) {
      if (!(it->second.prot & MEM_W))
        return false;
    }

    return true;
  }

  // A range that contains X starts at X from now on. A region that contains it
  // goes: the program often uses only a few parts, and Unicorn would make two
  // regions of it, which takes longer the more there are.
  void split(uint64_t x) {
    auto pt = pieces.upper_bound(x);

    if (pt != pieces.begin() && (--pt)->first < x && x < pt->second.end)
      removePiece(pt);

    auto it = rangeAt(x);

    if (it != ranges.end() && it->first < x) {
      Range r = it->second;
      it->second.end = x;
      it->second.shm = r.shm = false;
      r.p += x - it->first;
      ranges[x] = r;
    }
  }

  // The range that starts at X becomes a part of the one before it, when the
  // two differ in nothing.
  void join(uint64_t x) {
    auto it = ranges.find(x);

    if (it == ranges.end() || it == ranges.begin())
      return;

    auto before = std::prev(it);
    Range &b = before->second;

    if (b.end == x && b.p + (x - before->first) == it->second.p &&
        b.sameKind(it->second)) {
      b.end = it->second.end;
      ranges.erase(it);
    }
  }

  bool addPiece(uint64_t s, uint64_t e, const Ranges::iterator &it) {
    if (pieces.size() >= MaxPieces)
      dropPieces();

    if (ucf->mem_map_ptr(uc, s, e - s, up(it->second.prot),
                         it->second.p + (s - it->first)) != UC_ERR_OK) {
      return false;
    }

    pieces[s] = {e, pieceCount++};
    return true;
  }

  void removePiece(std::map<uint64_t, Piece>::iterator pt) {
    const uint64_t s = pt->first, n = pt->second.end - s;

    // the same memory can come back with other contents
    if (rangeAt(s)->second.prot & MEM_X)
      ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_TB_REMOVE_CACHE, 2), s, s + n);

    ucf->mem_unmap(uc, s, n);
    pieces.erase(pt);
  }

  // Too many regions: half of them goes, the oldest first. Those with code stay
  // as long as there are enough others: the program runs one of them, and their
  // translations would be lost.
  void dropPieces() {
    std::vector<std::pair<uint64_t, uint64_t>> data, code; // age, start

    for (auto &p : pieces) {
      (rangeAt(p.first)->second.prot & MEM_X ? code : data)
          .push_back({p.second.age, p.first});
    }

    size_t n = MaxPieces / 2;
    const uint64_t pc = reg(Reg::PC) & ~1ull;

    for (auto *v : {&data, &code}) {
      std::sort(v->begin(), v->end());

      for (auto &p : *v) {
        auto pt = pieces.find(p.second);

        // The code around the pc: a translated block can reach into the next
        // page.
        if (n && (v == &data || pc + 8192 < pt->first ||
                  pc >= pt->second.end + 8192)) {
          removePiece(pt);
          n--;
        }
      }
    }
  }

  // Unicorn gets the parts of [A, A + N) that are mapped and not regions yet.
  // False if there was none.
  bool touch(uint64_t a, uint64_t n) {
    bool added = false;

    for (uint64_t x = a; x < a + n;) {
      auto it = rangeAt(x);

      if (it == ranges.end())
        break;

      auto next = pieces.upper_bound(x);

      if (next != pieces.begin() && std::prev(next)->second.end > x) {
        x = std::prev(next)->second.end;
        continue;
      }

      uint64_t s = it->first, e = it->second.end;

      if (e - s >= LazyMap) {
        const uint64_t cell = x & ~(LazyPiece - 1);
        s = std::max(s, cell);
        e = std::min(e, cell + LazyPiece);
      }

      if (next != pieces.begin())
        s = std::max(s, std::prev(next)->second.end);

      if (next != pieces.end())
        e = std::min(e, next->first);

      // Unicorn cannot get the signal of a page that the file does not have:
      // the access fails here instead.
      if (it->second.file && (e = std::min(e, fileEnd(it, x, e))) <= x)
        break;

      if (!addPiece(s, e, it))
        break;

      added = true;
      x = e;
    }

    return added;
  }

  // Where the file ends in [X, END) of the range IT, in whole pages of the
  // host.
  uint64_t fileEnd(const Ranges::iterator &it, uint64_t x, uint64_t end) {
    const uint64_t hp = hostPage(),
                   at = (uintptr_t)(it->second.p + (x - it->first)) % hp;
    auto has = [&](uint64_t a) {
      return fileHas(it->second.p + (a - it->first));
    };

    if (!has(x) && !coverTail(x))
      return x;

    if (has(end - 1))
      return end;

    // the file has the page LO after that of X, but not HI
    uint64_t lo = 0, hi = (end - 1 - x + at) / hp;

    while (hi - lo > 1) {
      const uint64_t mid = lo + (hi - lo) / 2;
      (has(x - at + mid * hp) ? lo : hi) = mid;
    }

    return x - at + hi * hp;
  }

  // A new mapping. It becomes a region at once unless it is large, there are
  // many, or it cannot be accessed.
  bool addRange(uint64_t addr, uint64_t size, const Range &r) {
    auto next = ranges.lower_bound(addr);

    if ((next != ranges.end() && next->first < addr + size) ||
        rangeAt(addr) != ranges.end()) {
      return false;
    }

    ranges[addr] = r;

    if (size < LazyMap && r.prot && pieces.size() < MaxPieces)
      touch(addr, size);

    return true;
  }

  static bool aligned(uint64_t addr, uint64_t size) {
    return size && addr % 4096 == 0 && size % 4096 == 0 && addr + size > addr &&
           (uint64_t)(size_t)size == size;
  }

  // Unmaps the host pages of [p, p + n), which no range holds any more, except
  // those that a remaining one shares.
  void releaseHost(uint8_t *p, uint64_t n) {
    const uintptr_t mask = (uintptr_t)hostPage() - 1, a = (uintptr_t)p,
                    e = a + (uintptr_t)n;
    uintptr_t lo = a & ~mask, hi = (e + mask) & ~mask;

    if (lo != a || hi != e) {
      for (auto &r : ranges) {
        const uintptr_t s = (uintptr_t)r.second.p,
                        t = s + (uintptr_t)(r.second.end - r.first);

        if (s < a && t > lo)
          lo = (a + mask) & ~mask;

        if (t > e && s < hi)
          hi = e & ~mask;
      }
    }

    if (lo < hi)
      munmap((void *)lo, hi - lo);
  }

  // ---- Memory ----
  bool map(uint64_t addr, uint64_t size, int prot) override {
    if (!aligned(addr, size))
      return false;

    void *p = mmap(nullptr, size, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);

    if (p == MAP_FAILED)
      return false;

    if (!addRange(
            addr, size,
            {addr + size, prot, (uint8_t *)p, false, false, false, true, 0})) {
      munmap(p, size);
      return false;
    }

    return true;
  }

  // The pages of a large mapping go back to the host instead of being
  // overwritten with zeros page by page.
  bool discard(uint64_t addr, uint64_t size) override {
    if (!covered(addr, size))
      return false;

    const uint64_t e = addr + size;

    for (auto it = rangeAt(addr); it != ranges.end() && it->first < e; ++it) {
      const uint64_t s = std::max(addr, it->first),
                     t = std::min(e, it->second.end);
      uint8_t *p = it->second.p + (s - it->first);

      if (!it->second.plain) {
        if (!Memory::discard(s, t - s))
          return false;
      } else {
        if (!discardHost(p, t - s))
          return false;

        changed(it, s, t);
      }
    }

    return true;
  }

  // Zeros [p, p + n) of a plain range. The host pages that lie inside go back
  // to the host.
  static bool discardHost(uint8_t *p, uint64_t n) {
    const uintptr_t mask = (uintptr_t)hostPage() - 1, a = (uintptr_t)p,
                    e = a + (uintptr_t)n;
    const uintptr_t lo = (a + mask) & ~mask, hi = e & ~mask;

    if (lo >= hi) {
      memset(p, 0, (size_t)n);
      return true;
    }

    memset(p, 0, lo - a);
    memset((void *)hi, 0, e - hi);
#ifdef __linux__
    return madvise((void *)lo, hi - lo, MADV_DONTNEED) == 0;
#else
    // MADV_DONTNEED of other hosts keeps the contents.
    return mmap((void *)lo, hi - lo, PROT_READ | PROT_WRITE,
                MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1,
                0) != MAP_FAILED;
#endif
  }

  bool protect(uint64_t addr, uint64_t size, int prot) override {
    if (!covered(addr, size))
      return false;

    const uint64_t e = addr + size;

    // Code that was translated while the page was executable would still run.
    if (!(prot & MEM_X))
      removeCode(addr, size);

    split(addr);
    split(e);

    for (auto it = ranges.find(addr); it != ranges.end() && it->first < e; ++it)
      it->second.prot = prot;

    for (auto pt = pieces.lower_bound(addr);
         pt != pieces.end() && pt->first < e; ++pt) {
      if (ucf->mem_protect(uc, pt->first, pt->second.end - pt->first,
                           up(prot)) != UC_ERR_OK) {
        return false;
      }
    }

    for (auto it = ranges.find(addr); it != ranges.end() && it->first < e;) {
      const uint64_t start = it->first;
      ++it;
      join(start);
    }

    join(e);

    if (pieces.size() >= MaxPieces)
      dropPieces();

    // Unicorn checks the permission only where it fills the TLB, and flushes
    // the TLB only when the right to write changes: a page that was read would
    // stay readable after PROT_NONE. After removeCode, which fills the TLB.
    if (!(prot & MEM_R) || !(prot & MEM_X))
      flushTlb();

    return true;
  }

  // Removes the translations of the executable regions in [ADDR, ADDR + SIZE).
  // One region at a time: Unicorn takes the range as one piece of its memory.
  void removeCode(uint64_t addr, uint64_t size) {
    auto pt = pieces.upper_bound(addr);

    if (pt != pieces.begin())
      --pt;

    for (; pt != pieces.end() && pt->first < addr + size; ++pt) {
      const uint64_t s = std::max(addr, pt->first),
                     e = std::min(addr + size, pt->second.end);

      if (s < e && (rangeAt(s)->second.prot & MEM_X))
        ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_TB_REMOVE_CACHE, 2), s, e);
    }
  }

  // The loader has written to [S, E) of a range.
  void changed(const Ranges::iterator &it, uint64_t s, uint64_t e) {
    if (it->second.prot & MEM_X) {
      removeCode(s, e - s);

      // removing translations fills the TLB without a check of the permission
      if (!(it->second.prot & MEM_R))
        flushTlb();
    }
  }

  void codeAdded(uint64_t addr, uint64_t size) override {
    if (minMax)
      minMax->scan(addr, size);
  }

  void flushTlb() { ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_TLB_FLUSH, 0)); }

  bool unmap(uint64_t addr, uint64_t size) override {
    if (!covered(addr, size))
      return false;

    const uint64_t e = addr + size;
    auto whole = rangeAt(addr);

    if (size && whole->second.shm && whole->first == addr &&
        whole->second.end == e) {
      shmdt(whole->second.p); // macOS does not count an munmap as a detach
    }

    split(addr);
    split(e);

    for (auto pt = pieces.lower_bound(addr);
         pt != pieces.end() && pt->first < e;) {
      auto next = std::next(pt);
      removePiece(pt);
      pt = next;
    }

    for (auto it = ranges.lower_bound(addr);
         it != ranges.end() && it->first < e;) {
      uint8_t *p = it->second.p;
      const uint64_t n = it->second.end - it->first;
      it = ranges.erase(it);
      releaseHost(p, n);
    }

    return true;
  }

  bool mapHostFile(uint64_t addr, uint64_t size, int prot, int fd, uint64_t off,
                   bool writable) override {
    // Also shared for a file that is not open for writing: macOS does not show
    // later writes of the file in a private mapping. The program cannot make it
    // writable, and write() and hostPtr() refuse the range.
    return mapDescriptor(
        addr, size, fd, off, writable ? PROT_READ | PROT_WRITE : PROT_READ,
        MAP_SHARED,
        {addr + size, prot, nullptr, true, !writable, false, false, 0});
  }

  bool mapPrivateFile(uint64_t addr, uint64_t size, int prot, int fd,
                      uint64_t off) override {
    return mapDescriptor(
        addr, size, fd, off, PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_NORESERVE,
        {addr + size, prot, nullptr, false, false, false, false, 0});
  }

  bool mapDescriptor(uint64_t addr, uint64_t size, int fd, uint64_t off,
                     int hostProt, int flags, Range r) {
    // The host maps from the host page that holds OFF; the guest gets the
    // pointer inside of it.
    const uint64_t hp = hostPage(), delta = off % hp;

    if (!aligned(addr, size) || off % 4096)
      return false;

    const uint64_t len = roundup(delta + size, hp);
    void *m = mmap(nullptr, len, hostProt, flags, fd, (off_t)(off - delta));

    if (m == MAP_FAILED)
      return false;

    busCpu = this;
    watchBusErrors(onBusError);
    r.p = (uint8_t *)m + delta;
    r.file = ++fileCount;

    if (!addRange(addr, size, r)) {
      munmap(m, len);
      return false;
    }

    return true;
  }

  bool isShared(uint64_t addr) const override {
    auto it = rangeAt(addr);
    return it != ranges.end() && it->second.shared;
  }

  bool mapShared(uint64_t addr, uint64_t size, int prot) override {
    if (!aligned(addr, size))
      return false;

    void *p = mmap(nullptr, size, PROT_READ | PROT_WRITE,
                   MAP_SHARED | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);

    if (p == MAP_FAILED)
      return false;

    if (!addRange(
            addr, size,
            {addr + size, prot, (uint8_t *)p, true, false, false, false, 0})) {
      munmap(p, size);
      return false;
    }

    return true;
  }

  bool mapShm(uint64_t addr, uint64_t size, int prot, int shmid,
              uint64_t shmbytes, bool readOnly) override {
    const uint64_t hp = hostPage(), len = roundup(size, hp);

    if (!aligned(addr, size) || shmbytes > size)
      return false;

    void *p = mmap(nullptr, len, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (p == MAP_FAILED)
      return false;

    // Attached writable when permitted, even for a read-only attachment: the
    // guest's protection is Unicorn's.
#ifdef SHM_REMAP
    int flags = SHM_REMAP;
#else
    munmap(p, roundup(shmbytes, hp)); // macOS: shmat does not replace a mapping
    int flags = 0;
#endif
    void *q = shmat(shmid, p, flags);

    if (q == (void *)-1 && readOnly)
      q = shmat(shmid, p, flags | SHM_RDONLY);

    if (q != p || !addRange(addr, size,
                            {addr + size, prot, (uint8_t *)p, true, false, true,
                             false, 0})) {
      munmap(p, len);
      return false;
    }

    return true;
  }

  bool mapFile(uint64_t addr, uint64_t size, int prot, const Bytes &d,
               uint64_t off, uint64_t filesize, bool guestWrites) override {
    uint8_t *p =
        aligned(addr, size) ? hostBlock(d, off, filesize, size) : nullptr;

    if (!p)
      return Memory::mapFile(addr, size, prot, d, off, filesize, guestWrites);

    if (!addRange(addr, size,
                  {addr + size, prot, p, false, false, false, false, 0})) {
      munmap(p, size);
      return false;
    }

    return true;
  }

  bool region(uint64_t addr, uint64_t *start, uint64_t *end,
              int *prot) override {
    auto it = rangeAt(addr);

    if (it == ranges.end() && (it = ranges.upper_bound(addr)) == ranges.end())
      return false;

    *start = it->first;
    *end = it->second.end;
    *prot = it->second.prot;
    return true;
  }

  // Not for writes to code: write() removes the translation.
  uint8_t *hostPtr(uint64_t addr, size_t n, bool write) override {
    auto it = rangeAt(addr);

    if (it == ranges.end() || n > it->second.end - addr ||
        (write && (it->second.readOnly || it->second.prot & MEM_X))) {
      return nullptr;
    }

    uint8_t *p = it->second.p + (addr - it->first);

    if (it->second.file && n && !fileHas(p + n - 1))
      coverTail(addr + n - 1);

    return p;
  }

  bool read(uint64_t addr, void *buf, size_t n) override {
    if (!covered(addr, n))
      return false;

    for (uint8_t *out = (uint8_t *)buf; n;) {
      auto it = rangeAt(addr);
      const size_t k = (size_t)std::min<uint64_t>(n, it->second.end - addr);
      uint8_t *p = it->second.p + (addr - it->first);

      if (!it->second.file)
        memcpy(out, p, k);
      else if (!copyFile(addr, p, out, k, false))
        return false;

      out += k;
      addr += k;
      n -= k;
    }

    return true;
  }

  bool write(uint64_t addr, const void *buf, size_t n) override {
    if (!covered(addr, n))
      return false;

    for (auto it = rangeAt(addr);
         n && it != ranges.end() && it->first < addr + n; ++it) {
      if (it->second.readOnly)
        return false;
    }

    for (const uint8_t *in = (const uint8_t *)buf; n;) {
      auto it = rangeAt(addr);
      const size_t k = (size_t)std::min<uint64_t>(n, it->second.end - addr);
      uint8_t *p = it->second.p + (addr - it->first);

      if (!it->second.file)
        memcpy(p, in, k);
      else if (!copyFile(addr, p, (void *)in, k, true))
        return false;

      changed(it, addr, addr + k);
      in += k;
      addr += k;
      n -= k;
    }

    return true;
  }

  void keepContents(uint64_t addr, uint64_t size) override {
    for (auto it = rangeAt(addr); it != ranges.end() && it->first < addr + size;
         ++it) {
      const Range &r = it->second;

      if (r.file && !r.shared) {
        const uint64_t s = std::max(addr, it->first),
                       e = std::min(addr + size, r.end);
        copyInPlace(r.p + (s - it->first), e - s, PROT_READ | PROT_WRITE);
      }
    }
  }

  void filesCut() override {
    for (auto pt = pieces.begin(); pt != pieces.end();) {
      auto next = std::next(pt);

      if (rangeAt(pt->first)->second.file)
        removePiece(pt);

      pt = next;
    }
  }

  // ---- registers ----
  // Reg::PC of ARM32 carries the Thumb bit (bit 0) like the start address of
  // uc_emu_start.
  uint64_t reg(Reg r) override {
    uint64_t v = 0;
    ucf->reg_read(uc, ucReg(r), &v);

    if (r == Reg::PC && arch == ARCH_ARM32) {
      uint32_t cpsr = 0;
      ucf->reg_read(uc, UC_ARM_REG_CPSR, &cpsr);
      v |= cpsr >> 5 & 1;
    }

    return v;
  }

  void setReg(Reg r, uint64_t v) override {
    if (r == Reg::PC && arch == ARCH_ARM32) {
      // Writing the PC register resets the Thumb state in Unicorn, so write the
      // PC first and the CPSR after it.
      uint64_t pc = v & ~1ull;
      ucf->reg_write(uc, ucReg(r), &pc);
      uint32_t cpsr = 0;
      ucf->reg_read(uc, UC_ARM_REG_CPSR, &cpsr);
      // ARM or Thumb state, no IT block
      cpsr = (cpsr & ~0x0600fc20u) | (uint32_t)(v & 1) << 5;
      ucf->reg_write(uc, UC_ARM_REG_CPSR, &cpsr);
      return;
    }

    ucf->reg_write(uc, ucReg(r), &v);
  }

  bool setThreadPointer(uint64_t base) override {
    // The base of the segment, which contextSave and contextRestore carry with
    // the thread. UC_X86_REG_GS_BASE is for 64-bit mode only; the MSR
    // (IA32_GS_BASE) sets the base in 32-bit mode too. %gs itself stays 0:
    // Unicorn adds the base without checking the selector.
    if (arch == ARCH_X86_64)
      return ucf->reg_write(uc, UC_X86_REG_GS_BASE, &base) == UC_ERR_OK;

    if (arch != ARCH_I386)
      return false;

    uc_x86_msr msr = {0xc0000101, base};
    return ucf->reg_write(uc, UC_X86_REG_MSR, &msr) == UC_ERR_OK;
  }

  void initState() override {
    // VFP and NEON for ARM32 (CPACR, FPEXC), SSE for i386, nothing for x86_64
    switch (arch) {
    case ARCH_X86_64:
      break;
    case ARCH_I386: {
      // Unicorn's 32-bit mode starts with SSE disabled (#UD). Enable it as an
      // OS does: CR0.EM clear, CR0.MP set, and OSFXSR (bit 9) and OSXMMEXCPT
      // (bit 10) in CR4. Every Intel Mac has SSE3.
      uint64_t v = 0;
      ucf->reg_read(uc, UC_X86_REG_CR0, &v);
      v = (v & ~4ull) | 2;
      ucf->reg_write(uc, UC_X86_REG_CR0, &v);
      v = 0;
      ucf->reg_read(uc, UC_X86_REG_CR4, &v);
      v |= 3 << 9;
      ucf->reg_write(uc, UC_X86_REG_CR4, &v);
      break;
    }
    case ARCH_ARM32: {
      uint32_t v = 0;
      ucf->reg_read(uc, UC_ARM_REG_C1_C0_2, &v);
      v |= 0xf << 20;
      ucf->reg_write(uc, UC_ARM_REG_C1_C0_2, &v);
      v = 0x40000000;
      ucf->reg_write(uc, UC_ARM_REG_FPEXC, &v);
      break;
    }

    default: {
      uint64_t v = 3 << 20; // FP and SIMD: CPACR_EL1 FPEN, full access
      ucf->reg_write(uc, UC_ARM64_REG_CPACR_EL1, &v);
    }
    }
  }

  bool enablePtrauth() override {
    std::unique_ptr<PointerSigner> s(new PointerSigner(*ucf));

    if (!s->start() || !setUpPtrauth(*ucf, uc))
      return false;

    signer = std::move(s);
    return true;
  }

  bool checksPointers() const override { return signer != nullptr; }

  uint64_t stripPointer(uint64_t p) const override {
    return signer ? p & ((1ull << PtrauthAddressBits) - 1) : p;
  }

  void writeAuthPointers(const std::vector<AuthPointer> &pointers) override {
    if (!signer) {
      Memory::writeAuthPointers(pointers);
      return;
    }

    const std::vector<uint64_t> values = signer->sign(pointers);

    for (size_t i = 0; i < pointers.size(); i++)
      if (uint8_t *p = hostPtr(pointers[i].addr, 8, true))
        memcpy(p, &values[i], 8);
      else
        writeWord(pointers[i].addr, values[i], 8);
  }

  void stop() override { ucf->emu_stop(uc); }

  // Not uc_emu_stop: Unicorn also checks for a stop right after the memory
  // access of an instruction, and leaves the PC at that instruction. A stop
  // from another thread can arrive in between, and the next run then executes
  // the load or store again (ldr x8, [x23, x8] reads from a wrong address).
  // onBlock and onCount stop the run between two instructions.
  void kick() override { kicked = true; }

  void allowKicks() override {
    if (!kicks) {
      kicks = true;
      ucf->emu_stop(uc); // the current run has no onBlock yet
    }
  }

  std::vector<uint64_t> threadState() override {
    std::vector<uint64_t> v;

    if (arch == ARCH_X86_64) {
      static const int X64Registers[] = {
          UC_X86_REG_RAX, UC_X86_REG_RBX,    UC_X86_REG_RCX, UC_X86_REG_RDX,
          UC_X86_REG_RDI, UC_X86_REG_RSI,    UC_X86_REG_RBP, UC_X86_REG_RSP,
          UC_X86_REG_R8,  UC_X86_REG_R9,     UC_X86_REG_R10, UC_X86_REG_R11,
          UC_X86_REG_R12, UC_X86_REG_R13,    UC_X86_REG_R14, UC_X86_REG_R15,
          UC_X86_REG_RIP, UC_X86_REG_RFLAGS, UC_X86_REG_CS,  UC_X86_REG_FS,
          UC_X86_REG_GS};
      for (int id : X64Registers) {
        uint64_t x = 0;
        ucf->reg_read(uc, id, &x);
        v.push_back(id == UC_X86_REG_CS || id == UC_X86_REG_FS ||
                            id == UC_X86_REG_GS
                        ? x & 0xffff
                        : x);
      }
    } else if (arch == ARCH_I386) {
      for (int id : I386State) {
        uint32_t x = 0;
        ucf->reg_read(uc, id, &x);
        v.push_back(x);
      }
    } else if (arch == ARCH_ARM32) {
      for (int i = 0; i < 17; i++) {
        uint32_t x = 0;
        ucf->reg_read(uc,
                      i < 13    ? UC_ARM_REG_R0 + i
                      : i == 13 ? UC_ARM_REG_SP
                      : i == 14 ? UC_ARM_REG_LR
                      : i == 15 ? UC_ARM_REG_PC
                                : UC_ARM_REG_CPSR,
                      &x);
        v.push_back(x);
      }
    } else {
      for (int i = 0; i < 34; i++) {
        uint64_t x = 0;
        ucf->reg_read(uc,
                      i < 29    ? UC_ARM64_REG_X0 + i
                      : i == 29 ? UC_ARM64_REG_X29
                      : i == 30 ? UC_ARM64_REG_X30
                      : i == 31 ? UC_ARM64_REG_SP
                      : i == 32 ? UC_ARM64_REG_PC
                                : UC_ARM64_REG_NZCV,
                      &x);
        v.push_back(x);
      }
    }

    return v;
  }

  void setThreadState(const std::vector<uint64_t> &v) override {
    if (arch == ARCH_X86_64) {
      static const int X64Registers[] = {
          UC_X86_REG_RAX, UC_X86_REG_RBX,   UC_X86_REG_RCX, UC_X86_REG_RDX,
          UC_X86_REG_RDI, UC_X86_REG_RSI,   UC_X86_REG_RBP, UC_X86_REG_RSP,
          UC_X86_REG_R8,  UC_X86_REG_R9,    UC_X86_REG_R10, UC_X86_REG_R11,
          UC_X86_REG_R12, UC_X86_REG_R13,   UC_X86_REG_R14, UC_X86_REG_R15,
          UC_X86_REG_RIP, UC_X86_REG_RFLAGS};
      for (size_t i = 0;
           i < sizeof X64Registers / sizeof X64Registers[0] && i < v.size();
           i++)
        ucf->reg_write(uc, X64Registers[i], &v[i]);
    } else if (arch == ARCH_I386) {
      // Not the segment registers: %gs holds the thread data of the runtime.
      for (int i = 0; i < 11 && i < (int)v.size(); i++) {
        uint32_t x = (uint32_t)v[i];

        if (i != 8) // ss
          ucf->reg_write(uc, I386State[i], &x);
      }
    } else if (arch == ARCH_ARM32) {
      for (int i = 0; i < 15 && i < (int)v.size(); i++) {
        uint32_t x = (uint32_t)v[i];
        ucf->reg_write(uc,
                       i < 13    ? UC_ARM_REG_R0 + i
                       : i == 13 ? UC_ARM_REG_SP
                                 : UC_ARM_REG_LR,
                       &x);
      }

      // The PC first: writing it resets the Thumb state, which the CPSR then
      // sets.
      uint32_t pc = (uint32_t)v[15] & ~1u, cpsr = (uint32_t)v[16];
      ucf->reg_write(uc, UC_ARM_REG_PC, &pc);
      ucf->reg_write(uc, UC_ARM_REG_CPSR, &cpsr);
    } else {
      for (int i = 0; i < 34 && i < (int)v.size(); i++) {
        ucf->reg_write(uc,
                       i < 29    ? UC_ARM64_REG_X0 + i
                       : i == 29 ? UC_ARM64_REG_X29
                       : i == 30 ? UC_ARM64_REG_X30
                       : i == 31 ? UC_ARM64_REG_SP
                       : i == 32 ? UC_ARM64_REG_PC
                                 : UC_ARM64_REG_NZCV,
                       &v[i]);
      }
    }
  }

  bool takeRestart(uint64_t &pc) override {
    if (!restart)
      return false;

    pc = restart;
    restart = 0;
    return true;
  }

  bool keepRunningIn(uint64_t lo, uint64_t hi) override {
    keepLo = lo;
    keepHi = hi;
    return true;
  }

  bool run(uint64_t start, uint64_t until, uint64_t timeoutUs, uint64_t count,
           Fault &f) override {
    bool lost = false;
    pending.reset();
    restart = 0;
    badPc = 0;
    hitAt = ~0ull;
    watchType = 0;

    if (skipAt != (start & ~1ull))
      skipAt = ~0ull;

    // With a range to keep, the instructions are counted by onCount instead of
    // Unicorn's counter: a run that ends inside the range then goes on in the
    // same uc_emu_start, and not in many short runs of the caller.
    bool own = count && keepLo < keepHi;

    bool changed = setHook(countHook, own, UC_HOOK_CODE, (void *)onCount);
    changed |=
        setHook(blockHook, kicks && !own, UC_HOOK_BLOCK, (void *)onBlock);

    // the blocks translated before do not call the hooks, or still call the one
    // removed
    if (changed)
      ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_TB_FLUSH, 0));

    counted = 0;
    budget = count;

    Timer *t = nullptr;

    if (timeoutUs) {
      t = timer();
      std::lock_guard<std::mutex> lk(t->mu);
      t->deadline = std::chrono::steady_clock::now() +
                    std::chrono::microseconds(timeoutUs);
      t->armed = true;
      t->cv.notify_one();
    }

    uc_err e = ucf->emu_start(uc, start, until, 0, own ? 0 : count);

    // onInvalidInsn went on many times. Run the instruction after the hint
    // alone: if it is the invalid one, it fails again. If not, the run ends
    // early without a fault, and the caller goes on from there.
    if (hintCheck != ~0ull) {
      if (e == UC_ERR_INSN_INVALID && !pending) {
        // Blocks from a run without a count do not count, and would run on.
        ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_TB_FLUSH, 0));
        e = ucf->emu_start(uc, reg(Reg::PC), until, 0, 1);
      }

      hintCheck = ~0ull;
      hintResumes = 0;
    }

    // The stop in the hook of a watchpoint undoes the access: the pc is that of
    // the instruction. Run it once more, so that the debugger sees the access
    // done, as on x86.
    if (watchType && e == UC_ERR_OK && !pending) {
      int wt = watchType;
      uint64_t wa = watchAddr, pc = reg(Reg::PC);
      watchMute = true;

      // kick() can end a run before the instruction
      for (int i = 0; i < 2 && e == UC_ERR_OK && reg(Reg::PC) == pc; i++) {
        skipAt = pc & ~1ull;
        e = ucf->emu_start(uc, pc, until, 0, 1);
      }

      watchMute = false;
      watchType = wt;
      watchAddr = wa;
    }

    skipAt = ~0ull;

    if (lostCount) {
      showLostPages();
      filesCut();
      f.code = EXIT_READ_FAULT;
      f.text = BehindEnd;
      f.sig = 10;
      f.sigCode = 2;
      f.addr = lostAddr;
      f.access = 0;
      lost = true;
    }

    if (minMax)
      minMax->finish(e == UC_ERR_OK && !pending, reg(Reg::PC));

    if (t) {
      if (t->pid == getpid()) {
        std::lock_guard<std::mutex> lk(t->mu);
        t->armed = false;
      } else {
        // a guest fork() in the run: the thread is the parent's, the child
        // starts its own
        timerState = nullptr;
      }
    }

    if (pending) {
      std::unique_ptr<Fail> p = std::move(pending);
      throw *p;
    }

    // The TLB entry that Unicorn filled for the access stays, and the next
    // access would not be checked.
    if (e == UC_ERR_READ_PROT || e == UC_ERR_WRITE_PROT ||
        e == UC_ERR_FETCH_PROT) {
      flushTlb();
    }

    if (lost)
      return false;

    if (e != UC_ERR_OK) {
      faultFor(e, f);
      f.addr = e == UC_ERR_INSN_INVALID ? reg(Reg::PC) & ~1ull : badAddr;
      f.access = e == UC_ERR_READ_UNMAPPED || e == UC_ERR_READ_PROT ||
                         e == UC_ERR_READ_UNALIGNED
                     ? 1
                 : e == UC_ERR_WRITE_UNMAPPED || e == UC_ERR_WRITE_PROT ||
                         e == UC_ERR_WRITE_UNALIGNED
                     ? 2
                 : e == UC_ERR_FETCH_UNMAPPED || e == UC_ERR_FETCH_PROT ||
                         e == UC_ERR_FETCH_UNALIGNED
                     ? 3
                     : 0;

      auto it = rangeAt(badAddr);

      if (f.sig == 11 && it != ranges.end() && it->second.file) {
        f.text = BehindEnd;
        f.sig = 10;
        f.sigCode = 2;
      }

      if (badPc && e != UC_ERR_INSN_INVALID && e != UC_ERR_FETCH_UNMAPPED &&
          e != UC_ERR_FETCH_PROT) {
        setReg(Reg::PC, badPc);
      }

      return false;
    }

    return true;
  }

  bool setBreakpoint(uint64_t addr, bool on) override {
    auto it = bps.find(addr);

    if (on && it == bps.end()) {
      uc_hook h;

      if (ucf->hook_add(uc, &h, UC_HOOK_CODE, (void *)onBreak, this, addr,
                        addr) != UC_ERR_OK) {
        return false;
      }

      bps[addr] = h;
    } else if (!on && it != bps.end()) {
      ucf->hook_del(uc, it->second);
      bps.erase(it);
    } else {
      return true;
    }

    // Code that was translated before keeps running without the hook.
    ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_TB_REMOVE_CACHE, 2), addr, addr + 1);
    return true;
  }

  void skipBreakpointOnce(uint64_t addr) override { skipAt = addr; }

  bool setWatchpoint(uint64_t addr, uint64_t len, int type, bool on) override {
    auto key = std::make_tuple(addr, len, type);
    auto it = wps.find(key);

    if (on && it == wps.end()) {
      uc_hook h;
      int t = (type & 1 ? UC_HOOK_MEM_WRITE : 0) |
              (type & 2 ? UC_HOOK_MEM_READ : 0);

      if (!len || ucf->hook_add(uc, &h, t, (void *)onWatch, this, addr,
                                addr + len - 1) != UC_ERR_OK) {
        return false;
      }

      wps[key] = h;
    } else if (!on && it != wps.end()) {
      ucf->hook_del(uc, it->second);
      wps.erase(it);
    }

    return true;
  }

  bool watchpointHit(uint64_t &addr, int &type) override {
    addr = watchAddr;
    type = watchType;
    return watchType != 0;
  }

  uint64_t breakpointHit() override { return hitAt; }

  bool debugReg(const std::string &name, void *buf, size_t n,
                bool write) override {
    int id = debugRegId(name);

    if (id < 0 || n > 64)
      return false;

    uint8_t v[64] = {0};

    if (write) {
      memcpy(v, buf, n);

      // Writing the PC of ARM32 resets the Thumb state: keep the CPSR.
      uint32_t cpsr = 0;

      if (arch == ARCH_ARM32 && id == UC_ARM_REG_PC)
        ucf->reg_read(uc, UC_ARM_REG_CPSR, &cpsr);

      bool ok = ucf->reg_write(uc, id, v) == UC_ERR_OK;

      if (arch == ARCH_ARM32 && id == UC_ARM_REG_PC)
        ucf->reg_write(uc, UC_ARM_REG_CPSR, &cpsr);

      return ok;
    }

    if (ucf->reg_read(uc, id, v) != UC_ERR_OK)
      return false;

    memcpy(buf, v, n);
    return true;
  }

  Context contextSave() override {
    uc_context *c = nullptr;

    if (ucf->context_alloc(uc, &c) != UC_ERR_OK ||
        ucf->context_save(uc, c) != UC_ERR_OK) {
      throw Fail(EXIT_INTERNAL, "internal error: contextSave");
    }

    return c;
  }

  void contextRestore(Context c) override {
    ucf->context_restore(uc, (uc_context *)c);
  }

  void contextFree(Context c) override { ucf->context_free((uc_context *)c); }

protected:
  bool fileHasPage(uint64_t addr) override {
    auto it = rangeAt(addr);
    return it != ranges.end() && it->second.file &&
           fileHas(it->second.p + (addr - it->first));
  }

  bool putZeros(uint64_t addr, uint64_t size) override {
    uint8_t *p = rangeAt(addr)->second.p + (addr - rangeAt(addr)->first);
    return (uintptr_t)p % hostPage() == 0 && covered(addr, size) &&
           mmap(p, size, PROT_READ | PROT_WRITE,
                MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != MAP_FAILED;
  }

  bool showFile(uint64_t addr, uint64_t size) override {
    auto it = rangeAt(addr);
    return showFileAgain(it->second.p + (addr - it->first), size,
                         it->second.readOnly ? PROT_READ
                                             : PROT_READ | PROT_WRITE);
  }

private:
  static constexpr const char *BehindEnd =
      "access to a mapped file behind its end";

  // A SIGBUS in the code of Unicorn: another process has cut a file after its
  // pages became a region (otherwise see touch). Unicorn cannot leave the
  // access. It goes on with a page of zeros, and the run ends soon.
  struct {
    // the address of the page, and where the page of the file is meanwhile
    void *zeros, *file;
  } lostPages[16];
  size_t lostCount = 0;
  uint64_t lostAddr = 0; // of the first access

  static bool onBusError(void *address) {
    return busCpu->busError((uint8_t *)address);
  }

  bool busError(uint8_t *p) {
#ifdef __linux__
    for (auto &r : ranges) {
      if (!r.second.file || p < r.second.p ||
          p >= r.second.p + (r.second.end - r.first)) {
        continue;
      }

      const uint64_t addr = r.first + (uint64_t)(p - r.second.p),
                     hp = hostPage();

      if (coverTail(addr))
        return true;

      if (lostCount == sizeof lostPages / sizeof lostPages[0])
        return false;

      auto &l = lostPages[lostCount];
      l.zeros = p - (uintptr_t)p % hp;
      l.file = mmap(nullptr, hp, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

      if (l.file == MAP_FAILED ||
          mremap(l.zeros, hp, hp, MREMAP_MAYMOVE | MREMAP_FIXED, l.file) ==
              MAP_FAILED ||
          mmap(l.zeros, hp, PROT_READ | PROT_WRITE,
               MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED) {
        return false;
      }

      if (!lostCount++)
        lostAddr = addr;

      ucf->emu_stop(uc);
      return true;
    }
#endif
    return false;
  }

  void showLostPages() {
#ifdef __linux__
    for (; lostCount; lostCount--) {
      auto &l = lostPages[lostCount - 1];
      mremap(l.file, hostPage(), hostPage(), MREMAP_MAYMOVE | MREMAP_FIXED,
             l.zeros);
    }
#endif
  }

  uc_engine *uc = nullptr;
  ArchKind arch;
  CpuOptions opts;
  CpuHandler *handler;
  std::unique_ptr<PointerSigner> signer;   // while signatures are checked
  std::unique_ptr<SignedMinMaxFix> minMax; // arm64 and arm64_32
  // where the run has to start again: see onInvalid and onFetchHigh
  uint64_t restart = 0;
  // ARM32: how often onInvalidInsn went on after a hint since the last check in
  // run()
  uint64_t hintResumes = 0;
  // the instruction after a hint that run() has to check, ~0: none
  uint64_t hintCheck = ~0ull;
  // the address of the last invalid memory access (si_addr)
  uint64_t badAddr = 0;
  uint64_t badPc = 0; // and the pc of the access, 0: none
  // a Fail raised in a hook: rethrown by run()
  std::unique_ptr<Fail> pending;
  uint64_t keepLo = 0, keepHi = 0; // keepRunningIn
  // onCount, while a run has a count and a range to keep
  uc_hook countHook = 0;
  uint64_t counted = 0, budget = 0;
  // onBlock, in the runs without onCount once kick() is used
  uc_hook blockHook = 0;
  bool kicks = false; // allowKicks
  std::atomic<bool> kicked{false};

  // Adds or removes a hook. True when something changed.
  bool setHook(uc_hook &h, bool on, int type, void *fn) {
    if (on == (h != 0))
      return false;

    if (on) {
      ucf->hook_add(uc, &h, type, fn, this, 1, 0);
    } else {
      ucf->hook_del(uc, h);
      h = 0;
    }

    return true;
  }

  // The time limit of a run: one thread for all runs that sleeps until the
  // deadline of the current one (Unicorn's own timer would start a thread for
  // every run, and runs of a few hundred instructions are common with threads).
  // The thread is detached, and a guest fork() leaves it, with its mutex, to
  // the parent: the child leaks the Timer and starts another one. The
  // destructor tells the thread to end.
  struct Timer {
    std::mutex mu;
    std::condition_variable cv;
    std::chrono::steady_clock::time_point deadline;
    bool armed = false;
    bool quit = false; // the CPU is gone: the thread ends and frees the Timer
    pid_t pid = 0;
  };

  Timer *timerState = nullptr;

  Timer *timer() {
    if (!timerState) {
      Timer *t = new Timer;
      t->pid = getpid();
      std::thread([t, u = uc] {
        std::unique_lock<std::mutex> lk(t->mu);

        for (;;) {
          if (t->quit) {
            lk.unlock();
            delete t;
            return;
          }

          if (!t->armed) {
            t->cv.wait(lk);
          } else if (t->cv.wait_until(lk, t->deadline) ==
                         std::cv_status::timeout &&
                     t->armed &&
                     std::chrono::steady_clock::now() >= t->deadline) {
            t->armed = false;
            ucf->emu_stop(u);
          }
        }
      }).detach();
      timerState = t;
    }

    return timerState;
  }

  static void onBlock(uc_engine *u, uint64_t, uint32_t, void *user) {
    UnicornCpu *c = (UnicornCpu *)user;

    if (c->kicked.load(std::memory_order_relaxed)) {
      c->kicked = false;
      ucf->emu_stop(u);
    }
  }

  static void onCount(uc_engine *u, uint64_t address, uint32_t, void *user) {
    UnicornCpu *c = (UnicornCpu *)user;
    onBlock(u, address, 0, user);

    if (++c->counted > c->budget &&
        (address < c->keepLo || address >= c->keepHi)) {
      ucf->emu_stop(u);
    }
  }

  std::map<uint64_t, uc_hook> bps; // breakpoints of the debugger
  uint64_t skipAt = ~0ull, hitAt = ~0ull;
  // watchpoints: address, length, type
  std::map<std::tuple<uint64_t, uint64_t, int>, uc_hook> wps;
  uint64_t watchAddr = 0;
  int watchType = 0;      // of the access that hit a watchpoint, 0: none
  bool watchMute = false; // the instruction of the access runs again

  static uint32_t up(int p) {
    return (p & MEM_R ? UC_PROT_READ : 0) | (p & MEM_W ? UC_PROT_WRITE : 0) |
           (p & MEM_X ? UC_PROT_EXEC : 0);
  }

  // The Unicorn register number for a role.
  int ucReg(Reg r) {
    switch (arch) {
    case ARCH_ARM32:
      switch (r) {
      case Reg::PC:
        return UC_ARM_REG_PC;
      case Reg::LR:
        return UC_ARM_REG_LR;
      case Reg::SP:
        return UC_ARM_REG_SP;
      case Reg::FP:
        return UC_ARM_REG_R7;
      case Reg::NUMBER:
        return UC_ARM_REG_R12;
      case Reg::ARG0:
      case Reg::RESULT:
        return UC_ARM_REG_R0;
      case Reg::ARG1:
        return UC_ARM_REG_R1;
      case Reg::ARG2:
        return UC_ARM_REG_R2;
      case Reg::ARG3:
        return UC_ARM_REG_R3;
      case Reg::CPSR:
        return UC_ARM_REG_CPSR;
      default:
        break;
      }

      break;
    case ARCH_X86_64:
      switch (r) {
      case Reg::PC:
        return UC_X86_REG_RIP;
      case Reg::LR:
      case Reg::SP:
        return UC_X86_REG_RSP;
      case Reg::FP:
        return UC_X86_REG_RBP;
      case Reg::NUMBER:
      case Reg::RESULT:
        return UC_X86_REG_RAX;
      case Reg::ARG0:
        return UC_X86_REG_RDI;
      case Reg::ARG1:
        return UC_X86_REG_RSI;
      case Reg::ARG2:
        return UC_X86_REG_RDX;
      case Reg::ARG3:
        return UC_X86_REG_R10;
      case Reg::ARG4:
        return UC_X86_REG_R8;
      case Reg::ARG5:
        return UC_X86_REG_R9;
      default:
        break;
      }

      break;
    case ARCH_I386: // the registers of macho-runtime/syscalls/sys-i386.S
      switch (r) {
      case Reg::PC:
        return UC_X86_REG_EIP;
      case Reg::LR:
      case Reg::SP:
        return UC_X86_REG_ESP;
      case Reg::FP:
        return UC_X86_REG_EBP;
      case Reg::NUMBER:
      case Reg::RESULT:
        return UC_X86_REG_EAX;
      case Reg::ARG0:
        return UC_X86_REG_ECX;
      case Reg::ARG1:
        return UC_X86_REG_EDX;
      case Reg::ARG2:
        return UC_X86_REG_EBX;
      case Reg::ARG3:
        return UC_X86_REG_ESI;
      case Reg::ARG4:
        return UC_X86_REG_EDI;
      case Reg::ARG5:
        return UC_X86_REG_EBP;
      default:
        break;
      }

      break;
    default:
      switch (r) {
      case Reg::PC:
        return UC_ARM64_REG_PC;
      case Reg::LR:
        return UC_ARM64_REG_LR;
      case Reg::SP:
        return UC_ARM64_REG_SP;
      case Reg::FP:
        return UC_ARM64_REG_X29;
      case Reg::NUMBER:
        return UC_ARM64_REG_X16;
      case Reg::ARG0:
      case Reg::RESULT:
        return UC_ARM64_REG_X0;
      case Reg::ARG1:
        return UC_ARM64_REG_X1;
      case Reg::ARG2:
        return UC_ARM64_REG_X2;
      case Reg::ARG3:
        return UC_ARM64_REG_X3;
      case Reg::ARG4:
        return UC_ARM64_REG_X4;
      case Reg::ARG5:
        return UC_ARM64_REG_X5;
      default:
        break;
      }
    }

    throw Fail(EXIT_INTERNAL, "internal error: register not available");
  }

  // The Unicorn register of a name of the debugger's target description, -1:
  // none.
  int debugRegId(const std::string &r) {
    auto num = [&](const char *prefix, int count) {
      size_t l = strlen(prefix);

      if (r.compare(0, l, prefix) != 0 || r.size() == l || r.size() > l + 2)
        return -1;

      int k = 0;

      for (size_t i = l; i < r.size(); i++) {
        if (r[i] < '0' || r[i] > '9')
          return -1;

        k = k * 10 + (r[i] - '0');
      }

      return k < count ? k : -1;
    };
    int k;

    if (arch == ARCH_ARM64 || arch == ARCH_ARM64_32) {
      if ((k = num("x", 29)) >= 0)
        return UC_ARM64_REG_X0 + k;

      if ((k = num("v", 32)) >= 0)
        return UC_ARM64_REG_V0 + k;

      static const struct {
        const char *n;
        int id;
      } A64Registers[] = {
          {"x29", UC_ARM64_REG_X29},   {"x30", UC_ARM64_REG_X30},
          {"sp", UC_ARM64_REG_SP},     {"pc", UC_ARM64_REG_PC},
          {"cpsr", UC_ARM64_REG_NZCV}, {"fpsr", UC_ARM64_REG_FPSR},
          {"fpcr", UC_ARM64_REG_FPCR}};

      for (auto &x : A64Registers)
        if (r == x.n)
          return x.id;

      return -1;
    }

    if (arch == ARCH_ARM32) {
      if ((k = num("r", 13)) >= 0)
        return UC_ARM_REG_R0 + k;

      if ((k = num("d", 32)) >= 0)
        return UC_ARM_REG_D0 + k;

      return r == "sp"      ? UC_ARM_REG_SP
             : r == "lr"    ? UC_ARM_REG_LR
             : r == "pc"    ? UC_ARM_REG_PC
             : r == "cpsr"  ? UC_ARM_REG_CPSR
             : r == "fpscr" ? UC_ARM_REG_FPSCR
                            : -1;
    }

    if ((k = num("st", 8)) >= 0)
      return UC_X86_REG_ST0 + k;

    if ((k = num("xmm", arch == ARCH_X86_64 ? 16 : 8)) >= 0)
      return UC_X86_REG_XMM0 + k;

    if (arch == ARCH_X86_64 && (k = num("r", 16)) >= 8)
      return UC_X86_REG_R8 + (k - 8);

    static const struct {
      const char *n;
      int id;
    } Registers64[] = {{"rax", UC_X86_REG_RAX}, {"rbx", UC_X86_REG_RBX},
                       {"rcx", UC_X86_REG_RCX}, {"rdx", UC_X86_REG_RDX},
                       {"rsi", UC_X86_REG_RSI}, {"rdi", UC_X86_REG_RDI},
                       {"rbp", UC_X86_REG_RBP}, {"rsp", UC_X86_REG_RSP},
                       {"rip", UC_X86_REG_RIP}},
      Registers32[] = {{"eax", UC_X86_REG_EAX}, {"ebx", UC_X86_REG_EBX},
                       {"ecx", UC_X86_REG_ECX}, {"edx", UC_X86_REG_EDX},
                       {"esi", UC_X86_REG_ESI}, {"edi", UC_X86_REG_EDI},
                       {"ebp", UC_X86_REG_EBP}, {"esp", UC_X86_REG_ESP},
                       {"eip", UC_X86_REG_EIP}},
      Common[] = {{"eflags", UC_X86_REG_EFLAGS}, {"cs", UC_X86_REG_CS},
                  {"ss", UC_X86_REG_SS},         {"ds", UC_X86_REG_DS},
                  {"es", UC_X86_REG_ES},         {"fs", UC_X86_REG_FS},
                  {"gs", UC_X86_REG_GS},         {"fctrl", UC_X86_REG_FPCW},
                  {"fstat", UC_X86_REG_FPSW},    {"ftag", UC_X86_REG_FPTAG},
                  {"fiseg", UC_X86_REG_FCS},     {"fioff", UC_X86_REG_FIP},
                  {"foseg", UC_X86_REG_FDS},     {"fooff", UC_X86_REG_FDP},
                  {"fop", UC_X86_REG_FOP},       {"mxcsr", UC_X86_REG_MXCSR}};

    for (auto &x : arch == ARCH_X86_64 ? Registers64 : Registers32)
      if (r == x.n)
        return x.id;

    for (auto &x : Common)
      if (r == x.n)
        return x.id;

    return -1;
  }

  void setModel(const std::string &m) {
    int model = -1;

    if (arch == ARCH_ARM32) {
      if (m == "a7")
        model = UC_CPU_ARM_CORTEX_A7;
      else if (m == "a8")
        model = UC_CPU_ARM_CORTEX_A8;
      else if (m == "a9")
        model = UC_CPU_ARM_CORTEX_A9;
      else if (m == "1176")
        model = UC_CPU_ARM_1176;
      else if (m == "a15")
        model = UC_CPU_ARM_CORTEX_A15;
    } else if (arch == ARCH_I386) {
      if (m == "coreduo")
        model = UC_CPU_X86_COREDUO;
      else if (m == "core2duo")
        model = UC_CPU_X86_CORE2DUO;
      else if (m == "penryn")
        model = UC_CPU_X86_PENRYN;
    } else if (arch == ARCH_X86_64) {
      if (m == "haswell")
        model = UC_CPU_X86_HASWELL;
      else if (m == "skylake")
        model = UC_CPU_X86_SKYLAKE_CLIENT;
      else if (m == "nehalem")
        model = UC_CPU_X86_NEHALEM;
      else if (m == "qemu64")
        model = UC_CPU_X86_QEMU64;
    } else {
      if (m == "max")
        model = UC_CPU_ARM64_MAX;
      else if (m == "a72")
        model = UC_CPU_ARM64_A72;
      else if (m == "a57")
        model = UC_CPU_ARM64_A57;
      else if (m == "a53")
        model = UC_CPU_ARM64_A53;
    }

    if (model < 0) {
      throw Fail(EXIT_BAD_IMAGE,
                 "--cpu " + m + " is not a processor of this architecture");
    }

    ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_CPU_MODEL, 1), model);
  }

  // The access is undone by the stop; run() then executes the instruction once
  // more.
  static void onWatch(uc_engine *u, uc_mem_type type, uint64_t address, int,
                      int64_t, void *user) {
    UnicornCpu *c = (UnicornCpu *)user;

    if (!c->watchType && !c->watchMute) {
      c->watchType = type == UC_MEM_WRITE ? 1 : 2;
      c->watchAddr = address;
      ucf->emu_stop(u);
    }
  }

  static void onBreak(uc_engine *u, uint64_t address, uint32_t, void *user) {
    UnicornCpu *c = (UnicornCpu *)user;

    if (address == c->skipAt) {
      c->skipAt = ~0ull;
      return;
    }

    if (c->hitAt == ~0ull) {
      c->hitAt = address;
      ucf->emu_stop(u);
    }
  }

  static void onIntr(uc_engine *u, uint32_t intno, void *user) {
    UnicornCpu *c = (UnicornCpu *)user;

    try {
      c->handler->interrupt((int)intno);
    } catch (Fail &e) {
      c->pending.reset(new Fail(e));
      ucf->emu_stop(u);
    }
  }

  static void onMem64(uc_engine *u, uc_mem_type, uint64_t address, int, int64_t,
                      void *user) {
    UnicornCpu *c = (UnicornCpu *)user;

    if ((address & 15) == 0)
      return;

    uint64_t pc = c->reg(Reg::PC);
    uint32_t insn;

    if (!c->read(pc, &insn, 4))
      return;

    int need = needsAlignment64(insn);
    if (need && (address & (need - 1))) {
      c->pending.reset(
          new Fail(EXIT_ALIGN_FAULT,
                   fmt("unaligned access to 0x%llx, pc=0x%llx lr=0x%llx",
                       (unsigned long long)address, (unsigned long long)pc,
                       (unsigned long long)c->reg(Reg::LR))));
      ucf->emu_stop(u);
    }
  }

  // x86_64 `syscall` (macho-runtime/syscalls/sys-x86_64.S)
  static void onSyscall(uc_engine *u, void *user) {
    UnicornCpu *c = (UnicornCpu *)user;

    try {
      c->handler->syscallInsn();
    } catch (Fail &e) {
      c->pending.reset(new Fail(e));
      ucf->emu_stop(u);
    }
  }

  // arm64_32: Clang loads 4 byte constants with an 8 byte ldr and branches to
  // the result (indirect goto). The upper half is not part of the address: the
  // hardware takes 32 bit addresses. Unicorn does not, so a fetch from an
  // address above 4 GB continues at its low half when that is mapped (the run
  // is started again there). Data accesses above 4 GB are still faults.
  static bool onFetchHigh(uc_engine *u, uc_mem_type, uint64_t address, int,
                          int64_t, void *user) {
    UnicornCpu *c = (UnicornCpu *)user;
    uint64_t low = address & 0xffffffffull;

    if ((address >> 32) && low) {
      uint32_t t;

      if (!c->read(low, &t, 4))
        return false;

      c->restart = low;
    }

    return false;
  }

  // Whether the Thumb halfword at ADDR seems to be the second half of a 32-bit
  // instruction. Only a first half is 0xe800 or higher, and an instruction
  // starts after any other halfword, so an odd number of such halfwords in
  // front of ADDR makes it one. Data in the code can mislead this.
  bool endsWideInstruction(uint64_t addr) {
    uint16_t h;
    int n = 0;

    while (n < 64 && addr >= 2 && read(addr -= 2, &h, 2) && h >= 0xe800)
      n++;

    return n & 1;
  }

  // ARM32: Unicorn 2.1.4 reports the hints YIELD and WFE as invalid
  // instructions. They have already run then, and the pc is that of the next
  // instruction, so the run can go on. An invalid instruction right after a
  // hint looks the same and would come back here for ever. After HintResumes
  // times, also over several runs, run() finds out which of the two it is. A
  // longer instruction count is not checked: it ends the run, and --max-insns
  // has to stay exact.
  static constexpr uint64_t HintResumes = 1 << 20;

  static bool onInvalidInsn(uc_engine *, void *user) {
    UnicornCpu *c = (UnicornCpu *)user;
    uint64_t pc = c->reg(Reg::PC);
    uint64_t addr = pc & ~1ull;

    // the halfword at addr - 2 seems to end a 32-bit instruction
    bool secondHalf = false;

    // Thumb, hint 1 (YIELD) or 2 (WFE): 1011 1111 <hint> 0000, or the 32-bit
    // form f3af 800<hint>
    if (pc & 1) {
      uint16_t h, first;

      if (addr < 2 || !c->read(addr - 2, &h, 2))
        return false;

      if (h == 0x8001 || h == 0x8002) {
        if (addr < 4 || !c->read(addr - 4, &first, 2) || first != 0xf3af)
          return false;
      } else if (h == 0xbf10 || h == 0xbf20) {
        secondHalf = c->endsWideInstruction(addr - 2);
      } else {
        return false;
      }
    } else {
      // ARM, any condition: cccc 0011 0010 0000 1111 0000 0000 000x, x 1
      // (YIELD) or 2 (WFE)
      uint32_t w, base;

      if (addr < 4 || !c->read(addr - 4, &w, 4) ||
          ((base = w & 0x0fffffffu) != 0x0320f001u && base != 0x0320f002u)) {
        return false;
      }
    }

    if (addr == c->hintCheck)
      return false;

    // A doubtful hint is checked at once.
    if (c->budget > HintResumes ||
        (!secondHalf && ++c->hintResumes < HintResumes)) {
      return true;
    }

    c->hintCheck = addr;
    return false;
  }

  static void onMem32(uc_engine *u, uc_mem_type, uint64_t address, int, int64_t,
                      void *user) {
    UnicornCpu *c = (UnicornCpu *)user;

    if ((address & 31) == 0)
      return;

    uint32_t pc, cpsr;
    ucf->reg_read(u, UC_ARM_REG_PC, &pc);
    ucf->reg_read(u, UC_ARM_REG_CPSR, &cpsr);
    uint8_t b[4];

    if (!c->read(pc, b, 4))
      return;

    int hint, rn = 0;
    int need = needsAlignment32(b, cpsr & 0x20, hint, rn);
    uint32_t lr;
    ucf->reg_read(u, UC_ARM_REG_LR, &lr);

    if (hint) {
      uint32_t base;

      if (rn < 13)
        ucf->reg_read(u, UC_ARM_REG_R0 + rn, &base);
      else if (rn == 13)
        ucf->reg_read(u, UC_ARM_REG_SP, &base);
      else if (rn == 14)
        base = lr;
      else
        base = pc;

      if (base & (hint - 1)) {
        c->pending.reset(new Fail(
            EXIT_ALIGN_FAULT, fmt("alignment hint of %d bytes, base register "
                                  "r%d = 0x%08x, pc=0x%08x lr=0x%08x",
                                  hint, rn, base, pc, lr)));
        ucf->emu_stop(u);
      }

      return;
    }

    if (need && (address & (need - 1))) {
      c->pending.reset(
          new Fail(EXIT_ALIGN_FAULT,
                   fmt("unaligned access to 0x%08x, pc=0x%08x lr=0x%08x",
                       (unsigned)address, pc, lr)));
      ucf->emu_stop(u);
    }
  }

  // After the error, the PC of ARM32 is that of the start of the translated
  // block, not of the faulting instruction: the hook sees the right one.
  static bool onInvalid(uc_engine *, uc_mem_type type, uint64_t address,
                        int size, int64_t value, void *user) {
    UnicornCpu *c = (UnicornCpu *)user;
    const uint64_t n = size > 0 ? (uint64_t)size : 1;

    if ((type == UC_MEM_READ_UNMAPPED || type == UC_MEM_WRITE_UNMAPPED ||
         type == UC_MEM_FETCH_UNMAPPED) &&
        c->touch(address, n)) {
      // Unicorn can go on, but it may still use the entry of its TLB for the
      // unmapped page: a read returns 0 then, a write is lost, and changes of
      // code go unnoticed. After a write it finishes the block even when this
      // function returns false, so that a restart is not possible: the write is
      // done here too.
      if (type == UC_MEM_WRITE_UNMAPPED) {
        auto it = c->rangeAt(address);

        if (it->second.prot & MEM_W && n <= sizeof value &&
            address + n <= it->second.end) {
          uint8_t *p = it->second.p + (address - it->first);

          if (!it->second.file)
            memcpy(p, &value, n);
          else
            c->copyFile(address, p, &value, n, true);
        }

        return true;
      }

      // The run ends before the instruction and starts again there.
      c->restart = c->reg(Reg::PC);
      return false;
    }

    c->badAddr = address;
    c->badPc = c->reg(Reg::PC);
    return false;
  }

  void addHooks() {
    uc_hook h;
    ucf->hook_add(uc, &h, UC_HOOK_INTR, (void *)onIntr, this, 1, 0);
    ucf->hook_add(uc, &h, UC_HOOK_MEM_INVALID, (void *)onInvalid, this, 1, 0);

    if (arch == ARCH_X86_64) {
      ucf->hook_add(uc, &h, UC_HOOK_INSN, (void *)onSyscall, this, 1, 0,
                    UC_X86_INS_SYSCALL);
    }

    if (arch == ARCH_ARM64_32) {
      ucf->hook_add(uc, &h, UC_HOOK_MEM_FETCH_UNMAPPED, (void *)onFetchHigh,
                    this, 1, 0);
    }

    if (arch == ARCH_ARM32) {
      ucf->hook_add(uc, &h, UC_HOOK_INSN_INVALID, (void *)onInvalidInsn, this,
                    1, 0);
    }

    if (opts.checkAlign && (arch == ARCH_ARM64 || arch == ARCH_ARM64_32)) {
      ucf->hook_add(uc, &h, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE,
                    (void *)onMem64, this, 1, 0);
    } else if (opts.checkAlign && arch == ARCH_ARM32) {
      ucf->hook_add(uc, &h, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE,
                    (void *)onMem32, this, 1, 0);
    }
  }
};

} // namespace

std::unique_ptr<Cpu> makeUnicornCpu(ArchKind arch, const CpuOptions &o,
                                    CpuHandler *h) {
  ucf = loadUnicorn();
  return std::unique_ptr<Cpu>(new UnicornCpu(arch, o, h));
}
