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

// The configuration of dynarmic, the memory of the program, the callbacks of
// translated code, and the runs with green threads.
#include "dynarmic.h"
#include "support/bus-guard.h"
#include "support/own-descriptors.h"
#include <cstring>
#include <emmintrin.h>
#include <ctime>
#include <fcntl.h>
#include <iterator>
#include <sys/shm.h>
#include <sys/uio.h>
#include <thread>
#include <unistd.h>

namespace dynarmic {

// Green threads: the loader looks for signals, the time limit and the end of a
// time slice after this many instructions at the latest: linked blocks count
// instructions, but do not see HaltExecution.
const uint64_t MaxSlice = 1 << 20;

// After the end of a time slice inside the C library (keepRunningIn).
const unsigned MaxSteps = 4096;

thread_local DynarmicCpu::Thread *DynarmicCpu::tc = nullptr;
thread_local std::unique_lock<std::mutex> *DynarmicCpu::tlk = nullptr;

DynarmicCpu::DynarmicCpu(CpuHandler *h, bool ilp32, bool realThreads,
                         const std::string &cacheDir, uint64_t cacheSize)
    : handler(h), ilp32(ilp32), real(realThreads) {
  void *p = reserveArena();

  if (p == MAP_FAILED) {
    throw Fail(EXIT_INTERNAL,
               fmt("--dynarmic: cannot reserve 64 TB of address space: %s",
                   strerror(errno)));
  }

  base = (uint8_t *)p;

  if (real)
    cache = TranslationCache::open(cacheDir, cacheSize << 20);
}

// MACHO_RUN_TEST_CODE_SIZE=<MB>: for the tests only, less space for
// translations, so that it fills up.
static size_t codeSize() {
  const char *s = getenv("MACHO_RUN_TEST_CODE_SIZE");
  return s ? std::max(strtoul(s, nullptr, 10), 32ul) << 20 : CodeSize;
}

A64::UserConfig DynarmicCpu::config() {
  A64::UserConfig c{this};
  c.global_monitor = &monitor;
  c.fastmem_pointer = (uintptr_t)base;
  c.fastmem_address_space_bits = ArenaBits;
  c.silently_mirror_fastmem = false;
  // Inline atomics do not check the address: one between 2^46 and 2^47 can hit
  // the memory of the loader. But without them, casp gets a wrong address when
  // dynarmic runs out of host registers.
  c.fastmem_atomics = true;
  c.recompile_on_atomic_fastmem_failure = true;
  // The registers are those before the instruction when an access faults.
  c.check_halt_on_memory_access = true;
  c.check_halt_on_indirect_branch = true;
  c.halt_check_all_links = true;
  c.flags_look_ahead = false;
  c.define_unpredictable_behaviour = true;
  // Without checked pointers, the instructions of pointer authentication do
  // nothing. Otherwise dynarmic leaves them to InterpreterFallback. It has
  // pacga itself.
  c.ptrauth_address_keys_disabled = !checked;
  c.ptrauth_address_layout =
      A64::PAuthAddressLayout{ptrauth::AddressBits, false, true};
  c.ptrauth_generic_key = {{0x636920d871574e69ull, 0x0801f2e2858efc16ull}};
  // The timebase of Apple's CPUs.
  c.cntfrq_el0 = 24000000;
  c.wall_clock_cntpct = true;

  if (real) {
    c.shared_translations = true;
    // Counting instructions crashes with shared translations. HaltExecution
    // interrupts a thread.
    c.enable_cycle_counting = false;
    // An exclusive store is a compare-and-swap with the value that the load has
    // read. The global monitor would also notice a value that changed and
    // changed back, but it is one lock for all threads, and every store would
    // look at the state of every thread.
    c.fastmem_exclusive_access = true;
    c.unsafe_optimizations = true;
    c.optimizations = Dynarmic::all_safe_optimizations |
                      Dynarmic::OptimizationFlag::Unsafe_IgnoreGlobalMonitor;
    c.code_cache_size = codeSize();
    c.code_cache_low_water = CodeReserve;
    c.code_cache_low_halt = CodeFull;
    // Code that runs only a few times is interpreted: most blocks at the start
    // of a program. 16 was the fastest of 0 to 64, with and without the cache
    // on disk.
    c.interpret_threshold = 16;
  } else {
    c.enable_cycle_counting = true;
    // A store-exclusive across 16 bytes has to fault, which only the callback
    // notices.
    c.fastmem_exclusive_access = false;
  }

  return c;
}

void DynarmicCpu::makeJit(Thread &t) {
  A64::UserConfig c = config();
  c.tpidr_el0 = &t.tpidr;
  c.tpidrro_el0 = &t.tpidrro;

  if (!real) {
    t.theJit.emplace(c);
  } else {
    if (!code)
      code = A64::Jit::MakeSharedCode(c);

    t.theJit.emplace(c, code);
  }

  watchBusErrors(); // after dynarmic, which handles a SIGBUS of translated code
}

bool DynarmicCpu::enablePtrauth() {
  if (mainThread.theJit)
    return false;

  checked = true;
  return true;
}

void DynarmicCpu::writeAuthPointers(const std::vector<AuthPointer> &pointers) {
  for (const AuthPointer &p : pointers) {
    const uint64_t modifier =
        p.addressDiversity
            ? (p.addr & 0xffffffffffffull) | (uint64_t)p.diversity << 48
            : p.diversity;
    writeWord(p.addr,
              checked ? ptrauth::sign(p.value, modifier, (ptrauth::Key)p.key)
                      : p.value,
              8);
  }
}

// ---- memory ----

DynarmicCpu::Reading::Reading(DynarmicCpu &cpu) {
  if (!cpu.real)
    return;

  mine = &cpu.self().reading;

  for (;;) {
    // sequentially consistent, as the accesses of Changing: one of the two sees
    // the other
    mine->store(1);

    if (!cpu.changing.load())
      return;

    mine->store(0);

    while (cpu.changing.load())
      std::this_thread::yield();
  }
}

DynarmicCpu::Reading::~Reading() {
  if (mine)
    mine->store(0, std::memory_order_release);
}

DynarmicCpu::Changing::Changing(DynarmicCpu &cpu) : cpu(cpu) {
  if (!cpu.threadsRun())
    return;

  cpu.changing.store(true);

  for (auto &kv : cpu.threads)
    while (kv.second->reading.load())
      std::this_thread::yield();
}

DynarmicCpu::Changing::~Changing() {
  cpu.changing.store(false, std::memory_order_release);
}

DynarmicCpu::Regions::const_iterator DynarmicCpu::find(uint64_t addr) const {
  if (!real && last != regions.end() && addr >= last->first &&
      addr < last->second.end) {
    return last;
  }

  auto it = regions.upper_bound(addr);
  const auto found =
      it == regions.begin() || addr >= (--it)->second.end ? regions.end() : it;

  if (!real)
    last = found;

  return found;
}

// Whether [addr, addr + n) is mapped and every page has one of the rights PROT
// (0: any page will do). BAD: the first byte for which that is not so.
bool DynarmicCpu::allowed(uint64_t addr, uint64_t n, int prot,
                          uint64_t *bad) const {
  for (uint64_t a = addr, k = n; k;) {
    auto it = find(a);

    if (it == regions.end() || (prot && !(it->second.prot & prot))) {
      if (bad)
        *bad = a;

      return false;
    }

    const uint64_t part = std::min(k, it->second.end - a);
    a += part;
    k -= part;
  }

  return true;
}

// A region that contains ADDR starts there from now on.
void DynarmicCpu::split(uint64_t addr) {
  auto it = find(addr);

  if (it != regions.end() && it->first < addr) {
    const Region upper = it->second;
    regions[it->first].end = addr;
    regions[addr] = upper;
  }

  last = regions.end();
}

// The region that starts at ADDR becomes a part of the one before it, when the
// two have the same properties.
void DynarmicCpu::join(uint64_t addr) {
  auto it = regions.find(addr);

  if (it != regions.end() && it != regions.begin()) {
    Region &b = std::prev(it)->second;
    const Region &r = it->second;

    if (b.end == addr && b.prot == r.prot && b.shared == r.shared &&
        b.readOnly == r.readOnly && b.anonymous == r.anonymous &&
        b.file == r.file) {
      b.end = r.end;
      regions.erase(it);
    }
  }

  last = regions.end();
}

// A region starts before ADDR and goes on behind it.
bool DynarmicCpu::splits(uint64_t addr) const {
  auto it = find(addr);
  return it != regions.end() && it->first < addr;
}

// The host allows the two mappings more that a change of the regions can need,
// and the loader still gets memory for itself. A hole between two regions is a
// mapping of the reservation.
bool DynarmicCpu::hasRoom() {
  const size_t limit = hostMappings() - 500;
  hostCount += 2;

  if (regions.size() < 1000 || (fullSize && regions.size() + 100 > fullSize))
    return regions.size() < 1000;

  fullSize = 0;

  if (hostCount >= limit) {
    uint64_t end = 0;
    hostCount = 2;

    for (auto &r : regions) {
      hostCount += r.first == end ? 1 : 2;
      end = r.second.end;
    }

    fullSize = hostCount >= limit ? regions.size() : 0;
  }

  return !fullSize;
}

bool DynarmicCpu::place(uint64_t addr, uint64_t size, int prot, int flags,
                        Region r) {
  if (!size || addr % PageSize || size % PageSize || addr > ArenaSize ||
      size > ArenaSize - addr) {
    return false;
  }

  auto next = regions.lower_bound(addr);

  if ((next != regions.end() && next->first < addr + size) ||
      find(addr) != regions.end()) {
    return false;
  }

  if (!hasRoom()) {
    tooManyMappings();
    return false;
  }

  if (prot == MEM_X)
    openMemory();

  {
    Changing c(*this);

    if (mmap(base + addr, size, hostProt(prot), flags | MAP_FIXED, -1, 0) ==
        MAP_FAILED) {
      return false;
    }

    r.end = addr + size;
    r.prot = prot;
    regions[addr] = r;
  }

  // A block that ran into the unmapped page ends with a fault there.
  if (prot & MEM_X)
    codeChanged(addr, size);

  return true;
}

bool DynarmicCpu::map(uint64_t addr, uint64_t size, int prot) {
  return place(addr, size, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
               {.anonymous = true});
}

bool DynarmicCpu::mapShared(uint64_t addr, uint64_t size, int prot) {
  return place(addr, size, prot, MAP_SHARED | MAP_ANONYMOUS | MAP_NORESERVE,
               {.shared = true});
}

bool DynarmicCpu::mapFile(uint64_t addr, uint64_t size, int prot,
                          const Bytes &d, uint64_t off, uint64_t filesize,
                          bool guestWrites) {
  const uint64_t fileOffset = d.fileOff() + off;

  if (!d.mapped() || filesize > size || off + filesize > d.size() ||
      fileOffset % PageSize) {
    return Memory::mapFile(addr, size, prot, d, off, filesize, guestWrites);
  }

  if (!place(addr, size, MEM_R | MEM_W,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, {})) {
    return false;
  }

  // A mapping of a part of a page would show the file behind FILESIZE.
  const uint64_t whole = filesize & ~(PageSize - 1);

  if (whole &&
      mmap(base + addr, whole, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED,
           d.fd(), (off_t)fileOffset) == MAP_FAILED) {
    unmap(addr, size);
    return false;
  }

  memcpy(base + addr + whole, d.data() + off + whole, filesize - whole);
  return protect(addr, size, prot);
}

bool DynarmicCpu::mapHostFile(uint64_t addr, uint64_t size, int prot, int fd,
                              uint64_t off, bool writable) {
  if (off % PageSize ||
      !place(addr, size, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
             {.shared = true, .readOnly = !writable, .file = true})) {
    return false;
  }

  if (mmap(base + addr, size, hostProt(prot), MAP_SHARED | MAP_FIXED, fd,
           (off_t)off) == MAP_FAILED) {
    unmap(addr, size);
    return false;
  }

  return true;
}

bool DynarmicCpu::mapPrivateFile(uint64_t addr, uint64_t size, int prot, int fd,
                                 uint64_t off) {
  if (off % PageSize ||
      !place(addr, size, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
             {.file = true})) {
    return false;
  }

  if (mmap(base + addr, size, hostProt(prot),
           MAP_PRIVATE | MAP_FIXED | MAP_NORESERVE, fd,
           (off_t)off) == MAP_FAILED) {
    unmap(addr, size);
    return false;
  }

  return true;
}

// What other threads write to these pages at the same time can get lost.
void DynarmicCpu::keepContents(uint64_t addr, uint64_t size) {
  for (auto it = find(addr); it != regions.end() && it->first < addr + size;
       ++it) {
    const Region &r = it->second;

    if (r.file && !r.shared && hostProt(r.prot)) {
      const uint64_t s = std::max(addr, it->first),
                     e = std::min(addr + size, r.end);
      copyInPlace(base + s, e - s, hostProt(r.prot));
    }
  }
}

// A caller reads or writes the page anyway, so it is readable.
bool DynarmicCpu::fileHasPage(uint64_t addr) {
  auto it = find(addr);
  return it != regions.end() && it->second.file && fileHas(base + addr);
}

bool DynarmicCpu::putZeros(uint64_t addr, uint64_t size) {
  return mmap(base + addr, size, hostProt(find(addr)->second.prot),
              MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != MAP_FAILED;
}

bool DynarmicCpu::showFile(uint64_t addr, uint64_t size) {
  return showFileAgain(base + addr, size, hostProt(find(addr)->second.prot));
}

bool DynarmicCpu::mapShm(uint64_t addr, uint64_t size, int prot, int shmid,
                         uint64_t shmbytes, bool readOnly) {
  if (shmbytes > size ||
      !place(addr, size, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
             {.shared = true, .readOnly = readOnly})) {
    return false;
  }

  if (shmat(shmid, base + addr, SHM_REMAP | (readOnly ? SHM_RDONLY : 0)) ==
          (void *)-1 ||
      mprotect(base + addr, size, hostProt(prot)) != 0) {
    unmap(addr, size);
    return false;
  }

  return true;
}

bool DynarmicCpu::isShared(uint64_t addr) const {
  auto it = find(addr);
  return it != regions.end() && it->second.shared;
}

bool DynarmicCpu::protect(uint64_t addr, uint64_t size, int prot) {
  if (!coveredPages(addr, size))
    return false;

  if ((splits(addr) || splits(addr + size)) && !hasRoom()) {
    tooManyMappings();
    return false;
  }

  if (prot == MEM_X)
    openMemory();

  bool ok, changed = prot & MEM_X;

  {
    Changing c(*this);
    split(addr);
    split(addr + size);

    for (auto it = regions.find(addr);
         it != regions.end() && it->first < addr + size; ++it) {
      changed = changed || it->second.prot & MEM_X;
      it->second.prot = prot;
    }

    ok = mprotect(base + addr, size, hostProt(prot)) == 0;

    for (auto it = regions.find(addr);
         it != regions.end() && it->first <= addr + size;) {
      const uint64_t start = it->first;
      ++it;
      join(start);
    }
  }

  // After the change: another thread may translate the old code until then, and
  // the translation has to go.
  if (changed)
    codeChanged(addr, size);

  return ok;
}

bool DynarmicCpu::unmap(uint64_t addr, uint64_t size) {
  if (!coveredPages(addr, size))
    return false;

  bool ok = true, changed = false;
  // munmap does not fail. When the host does not allow the hole, the pages stay
  // until something replaces them.
  const bool keep = (splits(addr) || splits(addr + size)) && !hasRoom();

  {
    Changing c(*this);
    split(addr);
    split(addr + size);

    for (auto it = regions.find(addr);
         it != regions.end() && it->first < addr + size;) {
      changed = changed || it->second.prot & MEM_X;
      it = regions.erase(it);
    }

    last = regions.end();
    // This also detaches a System V segment.
    ok = keep || mmap(base + addr, size, PROT_NONE,
                      MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED,
                      -1, 0) != MAP_FAILED;
  }

  if (changed)
    codeChanged(addr, size);

  return ok;
}

// The kernel lets a process write to its own memory through this file whatever
// the protection of the page is. The child of a fork has to open its own.
void DynarmicCpu::openMemory() {
  if (real && memFd < 0) {
    LoaderFdLimit raised;
    memFd = loaderFd(open("/proc/self/mem", O_RDWR | O_CLOEXEC));
  }
}

bool DynarmicCpu::forced(uint64_t addr, void *buf, size_t n, bool write) const {
  const off_t at = (off_t)(uintptr_t)(base + addr);
  return memFd >= 0 && (write ? pwrite(memFd, buf, n, at)
                              : pread(memFd, buf, n, at)) == (ssize_t)n;
}

// The loader ignores the protection of the guest. FN(host address, bytes done,
// bytes) copies a part.
template <class F>
bool DynarmicCpu::copy(uint64_t addr, size_t n, bool write, F fn) {
  if (!allowed(addr, n, 0))
    return false;

  for (uint64_t a = addr; write && a < addr + n; a = find(a)->second.end)
    if (find(a)->second.readOnly)
      return false;

  for (size_t done = 0; done < n;) {
    const uint64_t a = addr + done;
    const Region r = find(a)->second;
    const size_t k = (size_t)std::min<uint64_t>(n - done, r.end - a);
    const int have = hostProt(r.prot),
              need = write ? PROT_READ | PROT_WRITE : PROT_READ;
    const uint64_t lo = a & ~(PageSize - 1), hi = roundup(a + k, PageSize);
    const bool lift = (have & need) != need;

    if (lift && threadsRun()) { // the other threads must not get the access
      std::vector<uint8_t> part(k);
      openMemory();

      if (write)
        fn(part.data(), done, k);

      if (forced(a, part.data(), k, write)) {
        if (!write)
          fn(part.data(), done, k);

        if (write && r.prot & MEM_X)
          codeChanged(a, k);

        done += k;
        continue;
      }
    }

    if (lift && mprotect(base + lo, hi - lo, need) != 0)
      return false;

    auto part = [&] { return guarded([&] { fn(base + a, done, k); }); };
    bool ok = true;

    if (r.file)
      ok = part() || (coverRange(a, k) && part());
    else
      fn(base + a, done, k);

    if (lift)
      mprotect(base + lo, hi - lo, have);

    if (!ok)
      return false;

    if (write && r.prot & MEM_X)
      codeChanged(a, k);

    done += k;
  }

  return true;
}

bool DynarmicCpu::read(uint64_t addr, void *buf, size_t n) {
  return copy(addr, n, false, [&](uint8_t *p, size_t done, size_t k) {
    memcpy((uint8_t *)buf + done, p, k);
  });
}

bool DynarmicCpu::write(uint64_t addr, const void *buf, size_t n) {
  return copy(addr, n, true, [&](uint8_t *p, size_t done, size_t k) {
    memcpy(p, (const uint8_t *)buf + done, k);
  });
}

uint8_t *DynarmicCpu::hostPtr(uint64_t addr, size_t n, bool write) {
  if (!allowed(addr, n, write ? MEM_W : MEM_R | MEM_W))
    return nullptr;

  if (n && find(addr + n - 1)->second.file && !fileHas(base + addr + n - 1))
    coverTail(addr + n - 1);

  return base + addr;
}

bool DynarmicCpu::discard(uint64_t addr, uint64_t size) {
  if (!coveredPages(addr, size))
    return false;

  for (auto it = find(addr); it != regions.end() && it->first < addr + size;
       ++it) {
    if (!it->second.anonymous)
      return Memory::discard(addr, size);
  }

  return madvise(base + addr, size, MADV_DONTNEED) == 0;
}

bool DynarmicCpu::region(uint64_t addr, uint64_t *start, uint64_t *end,
                         int *prot) {
  auto it = find(addr);

  if (it == regions.end() && (it = regions.upper_bound(addr)) == regions.end())
    return false;

  *start = it->first;
  *end = it->second.end;
  *prot = it->second.prot;
  return true;
}

void DynarmicCpu::codeChanged(uint64_t addr, uint64_t size) {
  if (addr + size <= addr)
    return;

  if (cache)
    cache->codeChanged(addr, size);

  // How a ldp or stp is translated depends on the barrier next to it
  // (isAtomicPair), which its block does not contain.
  const uint64_t from = addr < 4 ? 0 : addr - 4,
                 length = addr + size + 4 - from;

  if (code)
    A64::Jit::InvalidateCacheRange(*code, from, length);
  else if (mainThread.theJit)
    mainThread.theJit->InvalidateCacheRange(from, length);
}

void DynarmicCpu::imageLoaded(uint64_t addr, uint64_t size) {
  if (cache && allowed(addr, size, MEM_R))
    cache->imageLoaded(addr, addr + size, base + addr);
}

// Before the program runs.
void DynarmicCpu::startCache() {
  if (cache) {
    A64::Jit &jit = mainThread.jit(); // makes the space for translations
    // Machine::prepareProgram gives main of a dynamically linked program to the
    // start code of the C library.
    const uint64_t main = jit.GetRegister(1);
    cache->start(code, codeSize() | (uint64_t)checked, codeSize(),
                 stripPointer(main ? main : jit.GetPC()));
  }
}

// The program ends or starts another one.
void DynarmicCpu::saveCode() {
  if (cache)
    cache->save();
}

// ---- registers ----

static size_t number(Reg r) {
  switch (r) {
  case Reg::LR:
    return 30;
  case Reg::FP:
    return 29;
  case Reg::NUMBER:
    return 16;
  case Reg::ARG0:
  case Reg::RESULT:
    return 0;
  case Reg::ARG1:
  case Reg::ARG2:
  case Reg::ARG3:
  case Reg::ARG4:
  case Reg::ARG5:
    return 1 + ((size_t)r - (size_t)Reg::ARG1);
  default:
    throw Fail(EXIT_INTERNAL, "internal error: register not available");
  }
}

uint64_t DynarmicCpu::reg(Reg r) {
  A64::Jit &jit = self().jit();
  return r == Reg::PC   ? jit.GetPC()
         : r == Reg::SP ? jit.GetSP()
                        : jit.GetRegister(number(r));
}

void DynarmicCpu::setReg(Reg r, uint64_t v) {
  A64::Jit &jit = self().jit();

  if (r == Reg::PC)
    jit.SetPC(v);
  else if (r == Reg::SP)
    jit.SetSP(v);
  else
    jit.SetRegister(number(r), v);
}

std::vector<uint64_t> DynarmicCpu::stateOf(const A64::Jit &jit) {
  const auto x = jit.GetRegisters();
  std::vector<uint64_t> v(x.begin(), x.end());

  v.insert(v.end(), {jit.GetSP(), jit.GetPC(), jit.GetPstate() & 0xf0000000});
  return v;
}

void DynarmicCpu::changeState(A64::Jit &jit, const std::vector<uint64_t> &v) {
  for (size_t i = 0; i < v.size() && i < 34; i++)
    if (i < 31)
      jit.SetRegister(i, v[i]);
    else if (i == 31)
      jit.SetSP(v[i]);
    else if (i == 32)
      jit.SetPC(v[i]);
    else
      jit.SetPstate((uint32_t)v[i] & 0xf0000000);
}

Cpu::Context DynarmicCpu::contextSave() {
  Thread &t = self();
  A64::Jit &jit = t.jit();
  return new State{jit.GetRegisters(), jit.GetVectors(), jit.GetSP(),
                   jit.GetPC(),        t.tpidr,          jit.GetPstate(),
                   jit.GetFpcr(),      jit.GetFpsr()};
}

void DynarmicCpu::contextRestore(Context c) {
  const State &s = *(const State *)c;
  Thread &t = self();
  A64::Jit &jit = t.jit();

  jit.SetRegisters(s.x);
  jit.SetVectors(s.v);
  jit.SetSP(s.sp);
  jit.SetPC(s.pc);
  jit.SetPstate(s.pstate);
  jit.SetFpcr(s.fpcr);
  jit.SetFpsr(s.fpsr);
  t.tpidr = s.tpidr;
}

void DynarmicCpu::contextFree(Context c) { delete (State *)c; }

// ---- runs with green threads ----

void DynarmicCpu::stop() {
  // exit or abort of a thread: the program ends, and all its threads with it
  if (real) {
    ended = exited = true;
    wakeAll();
    return;
  }

  ending = true;
  mainThread.jit().HaltExecution(HaltReason::UserDefined1);
}

bool DynarmicCpu::keepRunningIn(uint64_t lo, uint64_t hi) {
  keepLo = lo;
  keepHi = hi;
  return true;
}

bool DynarmicCpu::run(uint64_t start, uint64_t until, uint64_t timeoutUs,
                      uint64_t count, Fault &f) {
  const uint64_t deadline = timeoutUs ? nowNs() + timeoutUs * 1000 : ~0ull;
  A64::Jit &jit = mainThread.jit();
  std::optional<Fault> &fault = mainThread.fault;

  ending = false;
  fault.reset();
  pending.reset();
  left = count ? count : ~0ull;
  jit.SetPC(start);

  for (unsigned steps = 0; !ending && !kicked.exchange(false) &&
                           jit.GetPC() != until && nowNs() < deadline;) {
    if (left && count != 1) {
      jit.Run();
    } else if (left) {
      left = 0;
      jit.Step();
    } else if (count != 1 && jit.GetPC() >= keepLo && jit.GetPC() < keepHi) {
      // A run ends at the end of a block, and the blocks that call the library
      // end inside it: look at every instruction. Let a call that takes longer
      // run on for a while.
      if (++steps % MaxSteps)
        jit.Step();
      else
        left = MaxSteps;
    } else {
      break;
    }

    if (pending) {
      std::unique_ptr<Fail> p = std::move(pending);
      throw *p;
    }

    if (fault) {
      f = *fault;
      fault.reset();
      firstOfPair(f);
      return false;
    }
  }

  return true;
}

// ---- called by dynarmic ----

// The program does ACCESS to BAD, which is not allowed. The current run ends,
// with the pc at the instruction.
void DynarmicCpu::raise(uint64_t bad, Access access) {
  Thread &t = self();

  if (t.fault)
    return;

  static const char *const Unmapped[] = {
      "read from unmapped memory", "write to unmapped memory",
      "instruction fetch from unmapped memory"};
  static const char *const Denied[] = {
      "read from protected memory", "write to read-only memory",
      "instruction fetch from non-executable memory"};
  static const int Codes[] = {EXIT_READ_FAULT, EXIT_WRITE_FAULT,
                              EXIT_FETCH_FAULT};
  const auto it = find(bad);
  const bool mapped = it != regions.end();
  const int need = access == READ    ? MEM_R | MEM_W
                   : access == WRITE ? MEM_W
                                     : MEM_X;

  // The signals of xnu: SIGSEGV (SEGV_MAPERR), SIGBUS (BUS_ADRERR).
  Fault &f = t.fault.emplace();
  f.code = mapped ? EXIT_PROT_FAULT : Codes[access - 1];
  f.text = !mapped                  ? Unmapped[access - 1]
           : it->second.prot & need ? "access to a mapped file behind its end"
                                    : Denied[access - 1];
  f.sig = mapped ? 10 : 11;
  f.sigCode = mapped ? 2 : 1;
  f.addr = bad;
  f.access = access;
  t.jit().HaltExecution(HaltReason::MemoryAbort);
}

// dynarmic may access the second register of a pair first. The CPU reports the
// first address that is not allowed.
void DynarmicCpu::firstOfPair(Fault &f) {
  Thread &t = self();
  A64::Jit &jit = t.jit();
  uint32_t insn;

  // ldp, stp, ldnp, stnp of general or vector registers
  if (f.access == FETCH || f.code == EXIT_ALIGN_FAULT ||
      !read(jit.GetPC(), &insn, 4) || (insn >> 25 & 0x1d) != 0x14) {
    return;
  }

  const bool vector = insn >> 26 & 1, post = (insn >> 23 & 3) == 1;
  const uint32_t opc = insn >> 30;
  const int size = vector ? 4 << opc : opc == 2 ? 8 : 4;
  const int64_t offset = (int64_t)((int32_t)(insn << 10) >> 25) * size;
  const uint64_t addr =
      jit.GetRegister(insn >> 5 & 31) + (post ? 0 : (uint64_t)offset);
  uint64_t bad;

  if (!allowed(addr, 2 * (uint64_t)size,
               f.access == WRITE ? MEM_W : MEM_R | MEM_W, &bad) &&
      bad != f.addr) {
    t.fault.reset();
    raise(bad, (Access)f.access);
    jit.ClearHalt(HaltReason::MemoryAbort);
    f = *t.fault;
    t.fault.reset();
  }
}

// The CPU ignores the top byte of a data address.
static uint64_t untagged(uint64_t addr) { return addr & ~ptrauth::Tag; }

// The first byte of ADDR..ADDR+N that a mapped file does not have.
uint64_t DynarmicCpu::lostByte(uint64_t addr, uint64_t n) {
  const uint64_t next = (addr | (PageSize - 1)) + 1;
  return fileHasPage(addr) && next < addr + n ? next : addr;
}

// Copies *V from or to ADDR, where the program may do that. False when the host
// cannot: the page of a mapped file lies behind the end of the file.
template <class T> bool DynarmicCpu::access(uint64_t addr, T *v, bool write) {
  auto it = find(addr);

  if (it != regions.end() && it->second.file) {
    uint8_t *p = base + addr;
    return guarded([=] {
             if (write)
               memcpy(p, v, sizeof *v);
             else
               memcpy(v, p, sizeof *v);
           }) ||
           copyFile(addr, p, v, sizeof *v, write);
  }

  if (it != regions.end() &&
      (it->second.shared ||
       (!it->second.anonymous && !self().jit().InInterpreter()))) {
    const iovec here = {v, sizeof *v}, there = {base + addr, sizeof *v};
    return (write ? process_vm_writev(getpid(), &here, 1, &there, 1, 0)
                  : process_vm_readv(getpid(), &here, 1, &there, 1, 0)) ==
           (ssize_t)sizeof *v;
  }

  if (write)
    memcpy(base + addr, v, sizeof *v);
  else
    memcpy(v, base + addr, sizeof *v);

  return true;
}

template <class T> T DynarmicCpu::load(uint64_t tagged) {
  const uint64_t addr = untagged(tagged);
  Reading lock(*this);
  T v{};
  uint64_t bad;

  if (!allowed(addr, sizeof v, MEM_R | MEM_W, &bad))
    raise(bad | (tagged & ptrauth::Tag), READ);
  else if (!access(addr, &v, false))
    raise(lostByte(addr, sizeof v) | (tagged & ptrauth::Tag), READ);

  return v;
}

template <class T> void DynarmicCpu::store(uint64_t tagged, const T &v) {
  const uint64_t addr = untagged(tagged);
  Reading lock(*this);
  uint64_t bad;

  if (!allowed(addr, sizeof v, MEM_W, &bad))
    raise(bad | (tagged & ptrauth::Tag), WRITE);
  else if (!access(addr, const_cast<T *>(&v), true))
    raise(lostByte(addr, sizeof v) | (tagged & ptrauth::Tag), WRITE);
}

// T is an integer: also the 16 bytes of a casp go through cmpxchg16b in one
// piece (-mcx16).
template <class T>
bool DynarmicCpu::exchange(uint64_t tagged, T &expected, T desired) {
  const uint64_t addr = untagged(tagged);
  Reading lock(*this);
  uint64_t bad;

  if (!allowed(addr, sizeof(T), MEM_W, &bad)) {
    raise(bad | (tagged & ptrauth::Tag), WRITE);
    return false;
  }

  // Also what Apple's CPUs can do with an address that is not a multiple of the
  // size. cmpxchg16b needs that.
  if (sizeof(T) == 16 ? addr % 16 : addr % 16 + sizeof(T) > 16) {
    misaligned(addr);
    return false;
  }

  const T want = expected;
  auto swap = [&] {
    expected = __sync_val_compare_and_swap((T *)(base + addr), want, desired);
  };

  if (!find(addr)->second.file) {
    swap();
  } else if (!guarded(swap) &&
             !(coverRange(addr, sizeof(T)) && guarded(swap))) {
    raise(tagged, WRITE);
    return false;
  }

  return expected == want;
}

void DynarmicCpu::misaligned(uint64_t addr) {
  raise(addr, WRITE);
  Fault &f = *self().fault;
  f.code = EXIT_ALIGN_FAULT;
  f.text = "data abort (alignment fault of an exclusive or ordered access)";
  f.sig = 10;
  f.sigCode = 1;
}

template <class T, class V>
bool DynarmicCpu::storeExclusive(uint64_t addr, V value, V expected) {
  // Apple's CPUs only need an access inside 16 bytes
  if (addr % 16 + sizeof(V) > 16) {
    misaligned(addr);
    return false;
  }

  T e, d;
  memcpy(&e, &expected, sizeof e);
  memcpy(&d, &value, sizeof d);
  return exchange(addr, e, d);
}

// The instruction at ADDR. The caller has a Reading.
std::optional<uint32_t> DynarmicCpu::readCode(uint64_t addr) {
  uint32_t insn;

  if (addr % 4 || !allowed(addr, 4, MEM_X))
    return std::nullopt;

  const Region &r = find(addr)->second;

  if (r.prot & (MEM_R | MEM_W) && !r.shared) {
    memcpy(&insn, base + addr, 4);
  } else if (r.prot & (MEM_R | MEM_W)) {
    if (!access(addr, &insn, false))
      return std::nullopt;
  } else if (real ? !forced(addr, &insn, 4, false) : !read(addr, &insn, 4)) {
    return std::nullopt;
  }

  return insn;
}

// Whether INSN, a ldp or stp of two 64-bit registers, is an atomic access of 16
// bytes: Clang writes a load as ldp and dmb ishld, and a store as dmb ish and
// stp. dynarmic makes two accesses of every pair.
bool DynarmicCpu::isAtomicPair(uint64_t pc, uint32_t insn) {
  const uint32_t dmbIshld = 0xd50339bf, dmbIsh = 0xd5033bbf;

  switch (insn & 0xffc00000) {
  case 0xa9400000: // ldp with an offset
    return readCode(pc + 4) == dmbIshld;
  case 0xa9000000: // stp with an offset
    return readCode(pc - 4) == dmbIsh;
  }

  return false;
}

// Runs the atomic pair at PC. False if there is none.
bool DynarmicCpu::atomicPair(uint64_t pc) {
  std::optional<uint32_t> insn;
  {
    Reading lock(*this);
    insn = readCode(pc);

    if (!insn || !isAtomicPair(pc, *insn))
      return false;
  }

  const uint32_t second = *insn >> 10 & 31, n = *insn >> 5 & 31,
                 first = *insn & 31;
  const uint64_t tagged =
                     regOrSp(n) +
                     (uint64_t)((int64_t)((int32_t)(*insn << 10) >> 25) * 8),
                 addr = untagged(tagged);
  const bool write = !(*insn >> 22 & 1);
  uint64_t v[2] = {regOrZero(first), regOrZero(second)};

  if (addr % 16) { // two accesses on every CPU
    for (int i = 0; i < 2 && !self().fault; i++)
      if (write)
        store(tagged + 8 * i, v[i]);
      else
        v[i] = load<uint64_t>(tagged + 8 * i);
  } else {
    Reading lock(*this);

    if (!allowed(addr, 16, write ? MEM_W : MEM_R | MEM_W)) {
      raise(tagged, write ? WRITE : READ);
    } else {
      // CPUs with AVX, which the loads of vectors rely on as well, make one
      // access of an aligned vector.
      auto go = [&] {
        if (write) {
          _mm_store_si128((__m128i *)(base + addr),
                          _mm_loadu_si128((const __m128i *)v));
        } else {
          _mm_storeu_si128((__m128i *)v,
                           _mm_load_si128((const __m128i *)(base + addr)));
        }
      };

      if (!guarded(go) && !(coverRange(addr, 16) && guarded(go)))
        raise(tagged, write ? WRITE : READ);
    }
  }

  if (self().fault)
    return true;

  if (!write) {
    setRegOrZero(first, v[0]);
    setRegOrZero(second, v[1]);
  }

  self().jit().SetPC(pc + 4);
  return true;
}

std::optional<uint32_t> DynarmicCpu::MemoryReadCode(uint64_t addr) {
  Reading lock(*this);
  const std::optional<uint32_t> insn = readCode(addr);

  if (!insn)
    return std::nullopt;

  if (real && isAtomicPair(addr, *insn))
    return 0; // undefined: dynarmic calls InterpreterFallback

  return checked ? ptrauth::withoutHint(*insn) : *insn;
}

uint8_t DynarmicCpu::MemoryRead8(uint64_t a) { return load<uint8_t>(a); }

uint16_t DynarmicCpu::MemoryRead16(uint64_t a) { return load<uint16_t>(a); }

uint32_t DynarmicCpu::MemoryRead32(uint64_t a) { return load<uint32_t>(a); }

uint64_t DynarmicCpu::MemoryRead64(uint64_t a) { return load<uint64_t>(a); }

A64::Vector DynarmicCpu::MemoryRead128(uint64_t a) {
  return load<A64::Vector>(a);
}

void DynarmicCpu::MemoryWrite8(uint64_t a, uint8_t v) { store(a, v); }

void DynarmicCpu::MemoryWrite16(uint64_t a, uint16_t v) { store(a, v); }

void DynarmicCpu::MemoryWrite32(uint64_t a, uint32_t v) { store(a, v); }

void DynarmicCpu::MemoryWrite64(uint64_t a, uint64_t v) { store(a, v); }

void DynarmicCpu::MemoryWrite128(uint64_t a, A64::Vector v) { store(a, v); }

bool DynarmicCpu::MemoryWriteExclusive8(uint64_t a, uint8_t v,
                                        uint8_t expected) {
  return storeExclusive<uint8_t>(a, v, expected);
}

bool DynarmicCpu::MemoryWriteExclusive16(uint64_t a, uint16_t v,
                                         uint16_t expected) {
  return storeExclusive<uint16_t>(a, v, expected);
}

bool DynarmicCpu::MemoryWriteExclusive32(uint64_t a, uint32_t v,
                                         uint32_t expected) {
  return storeExclusive<uint32_t>(a, v, expected);
}

bool DynarmicCpu::MemoryWriteExclusive64(uint64_t a, uint64_t v,
                                         uint64_t expected) {
  return storeExclusive<uint64_t>(a, v, expected);
}

bool DynarmicCpu::MemoryWriteExclusive128(uint64_t a, A64::Vector v,
                                          A64::Vector expected) {
  return storeExclusive<unsigned __int128>(a, v, expected);
}

A64::AtomicCompareExchangeResult
DynarmicCpu::MemoryAtomicCompareExchange(uint64_t addr, size_t size,
                                         void *expected, const void *desired) {
  bool ok = false;

  switch (size) {
  case 1:
    ok = exchange(addr, *(uint8_t *)expected, *(const uint8_t *)desired);
    break;
  case 2:
    ok = exchange(addr, *(uint16_t *)expected, *(const uint16_t *)desired);
    break;
  case 4:
    ok = exchange(addr, *(uint32_t *)expected, *(const uint32_t *)desired);
    break;
  case 8:
    ok = exchange(addr, *(uint64_t *)expected, *(const uint64_t *)desired);
    break;
  default: {
    unsigned __int128 e, d;
    memcpy(&e, expected, sizeof e);
    memcpy(&d, desired, sizeof d);
    ok = exchange(addr, e, d);
    memcpy(expected, &e, sizeof e);
  }
  }

  return self().fault ? A64::AtomicCompareExchangeResult::Abort
         : ok         ? A64::AtomicCompareExchangeResult::Exchanged
                      : A64::AtomicCompareExchangeResult::Mismatch;
}

// The exception numbers of Machine::interrupt. With real threads the thread
// leaves the translated code first: other threads may change it while this one
// handles the call.
void DynarmicCpu::interrupt(int number) {
  if (real) {
    Thread &t = self();
    t.trap = number == 2   ? Stop::CALL
             : number == 7 ? Stop::BREAKPOINT
                           : Stop::UNDEFINED;
    t.jit().HaltExecution(HaltReason::UserDefined1);
    return;
  }

  try {
    handler->interrupt(number);
  } catch (Fail &e) {
    pending.reset(new Fail(e));
    stop();
  }
}

void DynarmicCpu::CallSVC(uint32_t) { interrupt(2); }

void DynarmicCpu::ExceptionRaised(uint64_t pc, A64::Exception e) {
  A64::Jit &jit = self().jit();
  jit.SetPC(pc); // dynarmic has set the next one

  if (e == A64::Exception::NoExecuteFault) {
    if (checked)
      jit.SetPC(pc = ptrauth::faultAddress(pc));

    Reading lock(*this);
    const uint64_t low = (uint32_t)pc;

    // arm64_32: Clang loads 4 byte constants with an 8 byte ldr and jumps to
    // the result, and the CPU takes 32-bit addresses. The run goes on at the
    // low half if that is mapped, as UnicornCpu::onFetchHigh.
    if (ilp32 && pc != low && low && allowed(low, 4, 0)) {
      jit.SetPC(low);
      return;
    }

    raise(pc, FETCH);
  } else {
    interrupt(e == A64::Exception::Breakpoint ? 7 : 1);
  }
}

// An undefined instruction, or one that dynarmic does not implement: it does
// not tell them apart.
void DynarmicCpu::InterpreterFallback(uint64_t pc, size_t) {
  self().jit().SetPC(pc);

  if ((checked && authenticate(pc)) || (real && atomicPair(pc)))
    return;

  interrupt(1);
}

uint64_t DynarmicCpu::regOrSp(uint32_t number) {
  return number == 31 ? self().jit().GetSP() : self().jit().GetRegister(number);
}

uint64_t DynarmicCpu::regOrZero(uint32_t number) {
  return number == 31 ? 0 : self().jit().GetRegister(number);
}

void DynarmicCpu::setRegOrZero(uint32_t number, uint64_t v) {
  if (number != 31)
    self().jit().SetRegister(number, v);
}

// Runs the instruction of pointer authentication at PC. False if it is another
// one.
bool DynarmicCpu::authenticate(uint64_t pc) {
  A64::Jit &jit = self().jit();
  const std::optional<uint32_t> code = MemoryReadCode(pc);

  if (!code)
    return false;

  const uint32_t insn = *code, n = insn >> 5 & 31, d = insn & 31;

  // pacia ... autdb, and with bit 13 the modifier zero
  if ((insn & 0xffffc000) == 0xdac10000) {
    const bool zero = insn >> 13 & 1;
    const auto key = (ptrauth::Key)(insn >> 10 & 3);

    if (zero && n != 31)
      return false;

    const uint64_t modifier = zero ? 0 : regOrSp(n), v = regOrZero(d);
    setRegOrZero(d, insn >> 12 & 1 ? ptrauth::authenticate(v, modifier, key)
                                   : ptrauth::sign(v, modifier, key));
    jit.SetPC(pc + 4);
    return true;
  }

  if ((insn & 0xff200400) == 0xf8200400) { // ldraa, ldrab
    const auto key = insn >> 23 & 1 ? ptrauth::DB : ptrauth::DA;
    const int64_t offset =
        ((int64_t)(insn >> 22 & 1) * -512 + (insn >> 12 & 511)) * 8;
    const uint64_t address =
        ptrauth::authenticate(regOrSp(n), 0, key) + (uint64_t)offset;
    const uint64_t v = load<uint64_t>(address);

    if (self().fault)
      return true;

    if (insn >> 11 & 1) { // pre-index
      if (n == 31)
        jit.SetSP(address);
      else
        jit.SetRegister(n, address);
    }

    setRegOrZero(d, v);
    jit.SetPC(pc + 4);
    return true;
  }

  const bool ret = (insn & 0xfffffbff) == 0xd65f0bff, zero = !(insn >> 24 & 1);

  // braa, blraa and the forms without a modifier (braaz: bit 24 is clear, and
  // Rm is 31), retaa
  if (!ret && ((insn & 0xfedff800) != 0xd61f0800 || (zero && d != 31)))
    return false;

  const uint64_t modifier = ret ? jit.GetSP() : zero ? 0 : regOrSp(d);
  const uint64_t target =
      ptrauth::authenticate(ret ? jit.GetRegister(30) : regOrZero(n), modifier,
                            insn >> 10 & 1 ? ptrauth::IB : ptrauth::IA);

  if (!ret && insn >> 21 & 1) // blr
    jit.SetRegister(30, pc + 4);

  jit.SetPC(target);
  return true;
}

void DynarmicCpu::InstructionCacheOperationRaised(
    A64::InstructionCacheOperation op, uint64_t addr) {
  if (op == A64::InstructionCacheOperation::InvalidateByVAToPoU)
    codeChanged(addr & ~63ull, 64);
  else
    codeChanged(0, ArenaSize);
}

void DynarmicCpu::AddTicks(uint64_t n) { left -= std::min(left, n); }

uint64_t DynarmicCpu::GetTicksRemaining() { return std::min(left, MaxSlice); }

uint64_t DynarmicCpu::GetCNTPCT() {
  return (uint64_t)((unsigned __int128)nowNs() * 24 / 1000);
}

} // namespace dynarmic

std::string dynarmicCommit() { return DYNARMIC_COMMIT; }

bool dynarmicCanReserve() {
  void *p = dynarmic::reserveArena();

  if (p == MAP_FAILED)
    return false;

  munmap(p, dynarmic::ArenaSize);
  return true;
}

std::unique_ptr<Cpu> makeDynarmicCpu(CpuHandler *h, bool ilp32,
                                     bool realThreads,
                                     const std::string &cacheDir,
                                     uint64_t cacheSize) {
  return std::unique_ptr<Cpu>(
      new dynarmic::DynarmicCpu(h, ilp32, realThreads, cacheDir, cacheSize));
}
