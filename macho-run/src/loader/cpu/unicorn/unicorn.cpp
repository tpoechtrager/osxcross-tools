#include "alignment.h"
#include "lse-minmax.h"
#include "ptrauth.h"
#include "unicorn-api.h"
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

#ifndef MAP_NORESERVE // FreeBSD reserves no swap for anonymous memory
#define MAP_NORESERVE 0
#endif

namespace {

const UcApi* ucf; // set by makeUnicornCpu before the first use

// Fault table of Unicorn errors.
bool faultFor(uc_err e, Fault& f) {
  struct {
    uc_err e;
    int code;
    const char* text;
  } t[] = {
      {UC_ERR_INSN_INVALID, EXIT_UNDEFINED, "undefined instruction"},
      {UC_ERR_READ_UNMAPPED, EXIT_READ_FAULT, "read from unmapped memory"},
      {UC_ERR_WRITE_UNMAPPED, EXIT_WRITE_FAULT, "write to unmapped memory"},
      {UC_ERR_FETCH_UNMAPPED, EXIT_FETCH_FAULT, "instruction fetch from unmapped memory"},
      {UC_ERR_READ_PROT, EXIT_PROT_FAULT, "read from protected memory"},
      {UC_ERR_WRITE_PROT, EXIT_PROT_FAULT, "write to read-only memory"},
      {UC_ERR_FETCH_PROT, EXIT_PROT_FAULT, "instruction fetch from non-executable memory"},
      {UC_ERR_READ_UNALIGNED, EXIT_ALIGN_FAULT, "unaligned read"},
      {UC_ERR_WRITE_UNALIGNED, EXIT_ALIGN_FAULT, "unaligned write"},
      {UC_ERR_FETCH_UNALIGNED, EXIT_ALIGN_FAULT, "unaligned instruction fetch"},
      {UC_ERR_EXCEPTION, EXIT_OTHER_EXCEPTION, "CPU exception"},
  };

  for (auto& x : t) {
    if (x.e == e) {
      f.code = x.code;
      f.text = x.text;

      // The signal of Darwin: an unmapped address is SIGSEGV (SEGV_MAPERR), a protected one SIGBUS (BUS_ADRERR),
      // as xnu maps KERN_INVALID_ADDRESS and KERN_PROTECTION_FAILURE.
      if (e == UC_ERR_INSN_INVALID) {
        f.sig = 4; // SIGILL, ILL_ILLOPC
        f.sigCode = 1;
      } else if (e == UC_ERR_READ_UNMAPPED || e == UC_ERR_WRITE_UNMAPPED || e == UC_ERR_FETCH_UNMAPPED) {
        f.sig = 11;
        f.sigCode = 1;
      } else if (e == UC_ERR_READ_PROT || e == UC_ERR_WRITE_PROT || e == UC_ERR_FETCH_PROT) {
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
const int I386_STATE[16] = {UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ECX,    UC_X86_REG_EDX,
                            UC_X86_REG_EDI, UC_X86_REG_ESI, UC_X86_REG_EBP,    UC_X86_REG_ESP,
                            UC_X86_REG_SS,  UC_X86_REG_EFLAGS, UC_X86_REG_EIP, UC_X86_REG_CS,
                            UC_X86_REG_DS,  UC_X86_REG_ES,  UC_X86_REG_FS,     UC_X86_REG_GS};

class UnicornCpu : public Cpu {
public:
  UnicornCpu(ArchKind a, const CpuOptions& o, CpuHandler* h) : arch(a), opts(o), handler(h) {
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
      throw Fail(EXIT_INTERNAL, std::string("internal error: ") + ucf->strerror(e));
    }

    setModel(o.model);
    addHooks();

    if (a == ARCH_ARM64 || a == ARCH_ARM64_32) {
      minMax.reset(new SignedMinMaxFix(*ucf, uc, *this));
    }
  }

  ~UnicornCpu() {
    if (timerState && timerState->pid == getpid()) {
      std::lock_guard<std::mutex> lk(timerState->mu);
      timerState->quit = true;
      timerState->cv.notify_one();
    }

    ucf->close(uc);
  }

  struct Block {
    uint8_t* p;
    uint64_t size;
    bool shared;   // with other processes
    bool readOnly; // the host pages cannot be written
    bool shm;      // a System V segment starts at P
  };

  // Guest ranges that are host memory (mapFile, mapHostFile, mapShared). The guest works with 4 KB pages, the host
  // may have larger ones: P need not be host page aligned, and several blocks can share a host page.
  std::map<uint64_t, Block> blocks;
  bool readOnlyBlocks = false; // there is or was a block with readOnly

  // Whether a block whose host pages cannot be written overlaps [addr, addr + n).
  bool readOnlyHost(uint64_t addr, uint64_t n) const {
    if (!readOnlyBlocks) {
      return false;
    }

    auto it = blocks.upper_bound(addr);

    if (it != blocks.begin()) {
      --it;
    }

    for (; it != blocks.end() && it->first < addr + n; ++it) {
      if (it->second.readOnly && it->first + it->second.size > addr) {
        return true;
      }
    }

    return false;
  }

  static uint64_t hostPage() {
    static const uint64_t page = (uint64_t)sysconf(_SC_PAGESIZE);
    return page;
  }

  // Unmaps the host pages of [p, p + n), which no block or lazy range holds any more, except those that a remaining
  // one shares.
  void releaseHost(uint8_t* p, uint64_t n) {
    const uintptr_t mask = (uintptr_t)hostPage() - 1, a = (uintptr_t)p, e = a + (uintptr_t)n;
    uintptr_t lo = a & ~mask, hi = (e + mask) & ~mask;
    auto keep = [&](uint8_t* q, uint64_t size) {
      const uintptr_t s = (uintptr_t)q, t = s + (uintptr_t)size;

      if (s < a && t > lo) {
        lo = (a + mask) & ~mask;
      }

      if (t > e && s < hi) {
        hi = e & ~mask;
      }
    };

    for (auto& b : blocks) {
      keep(b.second.p, b.second.size);
    }

    for (auto& l : lazy) {
      keep(l.second.p, l.second.end - l.first);
    }

    if (lo < hi) {
      munmap((void*)lo, hi - lo);
    }
  }

  // A mapping of LazyMap bytes or more (the shadow memory of AddressSanitizer: terabytes) is host memory with
  // MAP_NORESERVE, whose pages exist once they are touched. Unicorn does not get it as one region: uc_mem_unmap and a
  // split of a region (mprotect or munmap of a part, MAP_FIXED over a part) take time in proportion to the size of
  // the region, about 15 s per terabyte, and AddressSanitizer maps parts of its reservations again and again. Instead
  // onInvalid gives Unicorn the piece of at most LazyPiece bytes around an address when the program first touches
  // it, and protect and unmap only change the pieces that exist.
  struct Lazy {
    uint64_t end;
    int prot;
    uint8_t* p; // the host memory of the start
  };

  static const uint64_t LazyMap = 1ull << 32;
  static const uint64_t LazyPiece = 1ull << 26;
  std::map<uint64_t, Lazy> lazy;       // [start, end) with one protection
  std::map<uint64_t, uint64_t> pieces; // [start, end) of lazy that are regions of Unicorn: a piece is the part of
                                       // one range of lazy in one aligned block of LazyPiece bytes

  std::map<uint64_t, Lazy>::iterator lazyAt(uint64_t a) {
    auto it = lazy.upper_bound(a);

    if (it == lazy.begin() || a >= (--it)->second.end) {
      return lazy.end();
    }

    return it;
  }

  // A range of lazy and a piece that contain X start at X from now on.
  void lazySplit(uint64_t x) {
    auto it = lazyAt(x);

    if (it != lazy.end() && it->first < x) {
      Lazy l = it->second;
      it->second.end = x;
      lazy[x] = {l.end, l.prot, l.p + (x - it->first)};
    }

    auto pt = pieces.upper_bound(x);

    if (pt != pieces.begin() && (--pt)->first < x && x < pt->second) {
      uint64_t e = pt->second;
      pt->second = x;
      pieces[x] = e;
    }
  }

  // Unicorn gets the pieces of [a, a + n) that are lazy and not yet regions. False if there was none.
  bool lazyTouch(uint64_t a, uint64_t n) {
    bool added = false;

    for (uint64_t x = a; x < a + n;) {
      auto it = lazyAt(x);

      if (it == lazy.end()) {
        break;
      }

      uint64_t cell = x & ~(LazyPiece - 1), s = std::max(it->first, cell),
               e = std::min(it->second.end, cell + LazyPiece);

      if (!pieces.count(s)) {
        if (ucf->mem_map_ptr(uc, s, e - s, up(it->second.prot), it->second.p + (s - it->first)) != UC_ERR_OK) {
          break;
        }

        pieces[s] = e;
        added = true;
      }

      x = e;
    }

    return added;
  }

  // Calls LAZYFN(s, e) for the parts of [a, e) in lazy and OTHERFN(s, e) for the others, in order. False when one
  // of them fails.
  template <class F, class G> bool lazyWalk(uint64_t a, uint64_t e, F lazyFn, G otherFn) {
    for (uint64_t x = a; x < e;) {
      auto it = lazyAt(x);
      uint64_t y;

      if (it != lazy.end()) {
        y = std::min(e, it->second.end);
        lazyFn(x, y);
      } else {
        auto nx = lazy.upper_bound(x);
        y = nx == lazy.end() ? e : std::min(e, nx->first);

        if (!otherFn(x, y)) {
          return false;
        }
      }

      x = y;
    }

    return true;
  }

  bool overlaps(uint64_t addr, uint64_t end) {
    auto it = lazy.lower_bound(end);
    uc_mem_region* r = nullptr;
    uint32_t n = 0;
    bool found = it != lazy.begin() && (--it)->second.end > addr;

    if (!found && ucf->mem_regions(uc, &r, &n) == UC_ERR_OK) {
      for (uint32_t i = 0; i < n && !found; i++) {
        found = r[i].begin < end && r[i].end >= addr;
      }

      ucf->free(r);
    }

    return found;
  }

  // ---- Memory ----
  bool map(uint64_t addr, uint64_t size, int prot) override {
    if (size < LazyMap) {
      return ucf->mem_map(uc, addr, size, up(prot)) == UC_ERR_OK;
    }

    if (addr + size < addr || overlaps(addr, addr + size)) {
      return false;
    }

    void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);

    if (p == MAP_FAILED) {
      return false;
    }

    lazy[addr] = {addr + size, prot, (uint8_t*)p};
    return true;
  }

  // The pages of a large mapping go back to the host instead of being overwritten with zeros page by page.
  bool discard(uint64_t addr, uint64_t size) override {
    uint64_t e = addr + size;
    bool all = e > addr;

    lazyWalk(addr, e, [](uint64_t, uint64_t) {}, [&](uint64_t, uint64_t) { return all = false; });

    if (!all) {
      return Memory::discard(addr, size);
    }

    bool ok = true;

    lazyWalk(addr, e, [&](uint64_t s, uint64_t t) {
      auto it = lazyAt(s);
      ok = discardHost(it->second.p + (s - it->first), t - s) && ok;
    }, [](uint64_t, uint64_t) { return false; });

    return ok;
  }

  // Zeros [p, p + n) of a lazy range. The host pages that lie inside go back to the host.
  static bool discardHost(uint8_t* p, uint64_t n) {
    const uintptr_t mask = (uintptr_t)hostPage() - 1, a = (uintptr_t)p, e = a + (uintptr_t)n;
    const uintptr_t lo = (a + mask) & ~mask, hi = e & ~mask;

    if (lo >= hi) {
      memset(p, 0, (size_t)n);
      return true;
    }

    memset(p, 0, lo - a);
    memset((void*)hi, 0, e - hi);
#ifdef __linux__
    return madvise((void*)lo, hi - lo, MADV_DONTNEED) == 0;
#else
    // MADV_DONTNEED of other hosts keeps the contents.
    return mmap((void*)lo, hi - lo, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED,
                -1, 0) != MAP_FAILED;
#endif
  }

  bool protect(uint64_t addr, uint64_t size, int prot) override {
    // Code that was translated while the page was executable would still run.
    if (!(prot & MEM_X)) {
      removeCode(addr, size);
    }

    if (!protectRegions(addr, size, prot)) {
      return false;
    }

    // Unicorn checks the permission only where it fills the TLB, and flushes the TLB only when the right to write
    // changes: a page that was read would stay readable after PROT_NONE. After removeCode, which fills the TLB.
    if (!(prot & MEM_R) || !(prot & MEM_X)) {
      flushTlb();
    }

    return true;
  }

  // Removes the translations of the executable regions in [ADDR, ADDR + SIZE). One region at a time: Unicorn takes
  // the range as one piece of its memory.
  void removeCode(uint64_t addr, uint64_t size) {
    uc_mem_region* r = nullptr;
    uint32_t n = 0;

    if (ucf->mem_regions(uc, &r, &n) != UC_ERR_OK) {
      return;
    }

    for (uint32_t i = 0; i < n; i++) { // END is the last byte
      const uint64_t s = std::max(addr, r[i].begin), e = std::min(addr + size, r[i].end + 1);

      if ((r[i].perms & UC_PROT_EXEC) && s < e) {
        ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_TB_REMOVE_CACHE, 2), s, e);
      }
    }

    ucf->free(r);
  }

  void codeAdded(uint64_t addr, uint64_t size) override {
    if (minMax) {
      minMax->scan(addr, size);
    }
  }

  void flushTlb() {
    ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_TLB_FLUSH, 0));
  }

  bool protectRegions(uint64_t addr, uint64_t size, int prot) {
    if (lazy.empty()) {
      return ucf->mem_protect(uc, addr, size, up(prot)) == UC_ERR_OK;
    }

    return lazyWalk(addr, addr + size, [&](uint64_t s, uint64_t e) {
      lazySplit(s);
      lazySplit(e);

      for (auto it = lazy.lower_bound(s); it != lazy.end() && it->first < e; ++it) {
        it->second.prot = prot;
      }

      for (auto pt = pieces.lower_bound(s); pt != pieces.end() && pt->first < e; ++pt) {
        ucf->mem_protect(uc, pt->first, pt->second - pt->first, up(prot));
      }
    }, [&](uint64_t s, uint64_t e) { return ucf->mem_protect(uc, s, e - s, up(prot)) == UC_ERR_OK; });
  }

  bool unmap(uint64_t addr, uint64_t size) override {
    if (lazy.empty()) {
      return unmapRegions(addr, size);
    }

    return lazyWalk(addr, addr + size, [&](uint64_t s, uint64_t e) {
      lazySplit(s);
      lazySplit(e);

      for (auto pt = pieces.lower_bound(s); pt != pieces.end() && pt->first < e;) {
        ucf->mem_unmap(uc, pt->first, pt->second - pt->first);
        pt = pieces.erase(pt);
      }

      for (auto it = lazy.lower_bound(s); it != lazy.end() && it->first < e;) {
        uint8_t* p = it->second.p;
        const uint64_t n = it->second.end - it->first;
        it = lazy.erase(it);
        releaseHost(p, n);
      }
    }, [&](uint64_t s, uint64_t e) { return unmapRegions(s, e - s); });
  }

  bool unmapRegions(uint64_t addr, uint64_t size) {
    bool ok = ucf->mem_unmap(uc, addr, size) == UC_ERR_OK;

    if (ok) { // the host memory of the blocks that overlap: unmap that part, keep the rest
      uint64_t end = addr + size;
      std::vector<std::pair<uint8_t*, uint64_t>> removed;

      for (auto it = blocks.begin(); it != blocks.end();) {
        uint64_t s = it->first, e = s + it->second.size;

        if (s < end && addr < e) {
          uint64_t cs = std::max(s, addr), ce = std::min(e, end);
          const Block b = it->second;
          uint8_t* p = b.p;

          if (b.shm && cs == s && ce == e) {
            shmdt(p); // macOS does not count an munmap as a detach
          }

          removed.push_back({p + (cs - s), ce - cs});
          it = blocks.erase(it);

          if (s < cs) {
            blocks[s] = {p, cs - s, b.shared, b.readOnly, false};
          }

          if (ce < e) {
            blocks[ce] = {p + (ce - s), e - ce, b.shared, b.readOnly, false};
          }
        } else {
          ++it;
        }
      }

      for (auto& r : removed) {
        releaseHost(r.first, r.second);
      }
    }

    return ok;
  }

  bool mapHostFile(uint64_t addr, uint64_t size, int prot, int fd, uint64_t off, uint64_t filebytes,
                   bool writable) override {
    // The host maps from the host page that holds OFF; the guest gets the pointer inside of it.
    const uint64_t hp = hostPage(), delta = off % hp;

    if (!size || addr % 4096 || size % 4096 || off % 4096) {
      return false;
    }

    const uint64_t len = roundup(delta + size, hp);
    const uint64_t fb = filebytes ? std::min(len, roundup(delta + filebytes, hp)) : 0;
    void* m = mmap(nullptr, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (m == MAP_FAILED) {
      return false;
    }

    // Also shared for a file that is not open for writing: macOS does not show later writes of the file in a private
    // mapping. The program cannot make it writable, and write() and hostPtr() refuse the range.
    if (fb && mmap(m, fb, writable ? PROT_READ | PROT_WRITE : PROT_READ, MAP_SHARED | MAP_FIXED, fd,
                   (off_t)(off - delta)) == MAP_FAILED) {
      munmap(m, len);
      return false;
    }

    uint8_t* p = (uint8_t*)m + delta;

    if (ucf->mem_map_ptr(uc, addr, size, up(prot), p) != UC_ERR_OK) {
      munmap(m, len);
      return false;
    }

    blocks[addr] = {p, size, true, !writable, false};
    readOnlyBlocks |= !writable;
    return true;
  }

  bool isShared(uint64_t addr) const override {
    auto it = blocks.upper_bound(addr);
    return it != blocks.begin() && (--it)->second.shared && addr - it->first < it->second.size;
  }

  bool mapShared(uint64_t addr, uint64_t size, int prot) override {
    if (!size || addr % 4096 || size % 4096) {
      return false;
    }

    void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);

    if (p == MAP_FAILED) {
      return false;
    }

    if (ucf->mem_map_ptr(uc, addr, size, up(prot), p) != UC_ERR_OK) {
      munmap(p, size);
      return false;
    }

    blocks[addr] = {(uint8_t*)p, size, true, false, false};
    return true;
  }

  bool mapShm(uint64_t addr, uint64_t size, int prot, int shmid, uint64_t shmbytes, bool readOnly) override {
    const uint64_t hp = hostPage(), len = roundup(size, hp);

    if (!size || addr % 4096 || size % 4096 || shmbytes > size) {
      return false;
    }

    void* p = mmap(nullptr, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (p == MAP_FAILED) {
      return false;
    }

    // Attached writable when permitted, even for a read-only attachment: the guest's protection is Unicorn's.
#ifdef SHM_REMAP
    int flags = SHM_REMAP;
#else
    munmap(p, roundup(shmbytes, hp)); // macOS: shmat does not replace a mapping
    int flags = 0;
#endif
    void* q = shmat(shmid, p, flags);

    if (q == (void*)-1 && readOnly) {
      q = shmat(shmid, p, flags | SHM_RDONLY);
    }

    if (q != p || ucf->mem_map_ptr(uc, addr, size, up(prot), p) != UC_ERR_OK) {
      munmap(p, len);
      return false;
    }

    blocks[addr] = {(uint8_t*)p, size, true, false, true};
    return true;
  }

  bool mapFile(uint64_t addr, uint64_t size, int prot, const Bytes& d, uint64_t off,
               uint64_t filesize, bool guest_writes) override {
    uint8_t* p =
        size && !(addr & 4095) && !(size & 4095) ? hostBlock(d, off, filesize, size) : nullptr;
    if (!p) {
      return Memory::mapFile(addr, size, prot, d, off, filesize, guest_writes);
    }

    if (ucf->mem_map_ptr(uc, addr, size, up(prot), p) != UC_ERR_OK) {
      munmap(p, size);
      return false;
    }

    blocks[addr] = {p, size, false, false, false};
    return true;
  }

  bool region(uint64_t addr, uint64_t* start, uint64_t* end, int* prot) override {
    uc_mem_region* r = nullptr;
    uint32_t n = 0;
    bool found = false;

    if (ucf->mem_regions(uc, &r, &n) != UC_ERR_OK) {
      return false;
    }

    for (uint32_t i = 0; i < n; i++) { // END is the last byte
      if (r[i].end >= addr && (!found || r[i].begin < *start)) {
        *start = r[i].begin;
        *end = r[i].end + 1;
        *prot = (r[i].perms & UC_PROT_READ ? MEM_R : 0) | (r[i].perms & UC_PROT_WRITE ? MEM_W : 0) |
                (r[i].perms & UC_PROT_EXEC ? MEM_X : 0);
        found = true;
      }
    }

    ucf->free(r);

    for (auto& l : lazy) { // the pieces of a range are inside it
      if (l.second.end > addr && (!found || l.first <= *start)) {
        *start = l.first;
        *end = l.second.end;
        *prot = l.second.prot;
        found = true;
        break;
      }
    }

    return found;
  }

  uint8_t* hostPtr(uint64_t addr, size_t n, bool write) override {
    auto l = lazyAt(addr);

    if (l != lazy.end()) {
      return n <= l->second.end - addr ? l->second.p + (addr - l->first) : nullptr;
    }

    auto it = blocks.upper_bound(addr);

    if (it == blocks.begin()) {
      return nullptr;
    }

    --it;
    return addr - it->first < it->second.size && n <= it->second.size - (addr - it->first) &&
                   !(write && it->second.readOnly)
               ? it->second.p + (addr - it->first)
               : nullptr;
  }

  bool read(uint64_t addr, void* buf, size_t n) override {
    if (!lazy.empty()) {
      lazyTouch(addr, n);
    }

    return ucf->mem_read(uc, addr, buf, n) == UC_ERR_OK;
  }

  bool write(uint64_t addr, const void* buf, size_t n) override {
    // uc_mem_write ignores the protection of the guest, so it would fault here.
    if (readOnlyHost(addr, n)) {
      return false;
    }

    if (!lazy.empty()) {
      lazyTouch(addr, n);
    }

    return ucf->mem_write(uc, addr, buf, n) == UC_ERR_OK;
  }

  // ---- registers ----
  // R_PC of ARM32 carries the Thumb bit (bit 0) like the start address of uc_emu_start.
  uint64_t reg(Reg r) override {
    uint64_t v = 0;
    ucf->reg_read(uc, ucReg(r), &v);

    if (r == R_PC && arch == ARCH_ARM32) {
      uint32_t cpsr = 0;
      ucf->reg_read(uc, UC_ARM_REG_CPSR, &cpsr);
      v |= cpsr >> 5 & 1;
    }

    return v;
  }

  void setReg(Reg r, uint64_t v) override {
    if (r == R_PC && arch == ARCH_ARM32) {
      // Writing the PC register resets the Thumb state in Unicorn, so write the PC first and the
      // CPSR after it.
      uint64_t pc = v & ~1ull;
      ucf->reg_write(uc, ucReg(r), &pc);
      uint32_t cpsr = 0;
      ucf->reg_read(uc, UC_ARM_REG_CPSR, &cpsr);
      cpsr = (cpsr & ~0x0600fc20u) | (uint32_t)(v & 1) << 5; // ARM or Thumb state, no IT block
      ucf->reg_write(uc, UC_ARM_REG_CPSR, &cpsr);
      return;
    }

    ucf->reg_write(uc, ucReg(r), &v);
  }

  bool setThreadPointer(uint64_t base) override {
    // The base of the segment, which contextSave and contextRestore carry with the thread. UC_X86_REG_GS_BASE is
    // for 64-bit mode only; the MSR (IA32_GS_BASE) sets the base in 32-bit mode too. %gs itself stays 0: Unicorn adds
    // the base without checking the selector.
    if (arch == ARCH_X86_64) {
      return ucf->reg_write(uc, UC_X86_REG_GS_BASE, &base) == UC_ERR_OK;
    }

    if (arch != ARCH_I386) {
      return false;
    }

    uc_x86_msr msr = {0xc0000101, base};
    return ucf->reg_write(uc, UC_X86_REG_MSR, &msr) == UC_ERR_OK;
  }

  void initState() override {
    switch (arch) { // VFP and NEON for ARM32 (CPACR, FPEXC), SSE for i386, nothing for x86_64
      case ARCH_X86_64:
        break;
      case ARCH_I386: {
        // Unicorn's 32-bit mode starts with SSE disabled (#UD). Enable it as an OS does: CR0.EM clear,
        // CR0.MP set, and OSFXSR (bit 9) and OSXMMEXCPT (bit 10) in CR4. Every Intel Mac has SSE3.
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

    if (!s->start() || !setUpPtrauth(*ucf, uc)) {
      return false;
    }

    signer = std::move(s);
    return true;
  }

  bool checksPointers() const override {
    return signer != nullptr;
  }

  uint64_t stripPointer(uint64_t p) const override {
    return signer ? p & ((1ull << PTRAUTH_ADDRESS_BITS) - 1) : p;
  }

  void writeAuthPointers(const std::vector<AuthPointer>& pointers) override {
    if (!signer) {
      Memory::writeAuthPointers(pointers);
      return;
    }

    const std::vector<uint64_t> values = signer->sign(pointers);

    for (size_t i = 0; i < pointers.size(); i++) {
      if (uint8_t* p = hostPtr(pointers[i].addr, 8, true)) {
        memcpy(p, &values[i], 8);
      } else {
        writeWord(pointers[i].addr, values[i], 8);
      }
    }
  }

  void stop() override {
    ucf->emu_stop(uc);
  }

  // Not uc_emu_stop: Unicorn also checks for a stop right after the memory access of an instruction, and leaves the
  // PC at that instruction. A stop from another thread can arrive in between, and the next run then executes the load
  // or store again (ldr x8, [x23, x8] reads from a wrong address). onBlock and onCount stop the run between two
  // instructions.
  void kick() override {
    kicked = true;
  }

  void allowKicks() override {
    if (!kicks) {
      kicks = true;
      ucf->emu_stop(uc); // the current run has no onBlock yet
    }
  }

  std::vector<uint64_t> threadState() override {
    std::vector<uint64_t> v;

    if (arch == ARCH_X86_64) {
      static const int r[] = {UC_X86_REG_RAX, UC_X86_REG_RBX, UC_X86_REG_RCX, UC_X86_REG_RDX, UC_X86_REG_RDI,
                              UC_X86_REG_RSI, UC_X86_REG_RBP, UC_X86_REG_RSP, UC_X86_REG_R8,  UC_X86_REG_R9,
                              UC_X86_REG_R10, UC_X86_REG_R11, UC_X86_REG_R12, UC_X86_REG_R13, UC_X86_REG_R14,
                              UC_X86_REG_R15, UC_X86_REG_RIP, UC_X86_REG_RFLAGS, UC_X86_REG_CS, UC_X86_REG_FS,
                              UC_X86_REG_GS};
      for (int id : r) {
        uint64_t x = 0;
        ucf->reg_read(uc, id, &x);
        v.push_back(id == UC_X86_REG_CS || id == UC_X86_REG_FS || id == UC_X86_REG_GS ? x & 0xffff : x);
      }
    } else if (arch == ARCH_I386) {
      for (int id : I386_STATE) {
        uint32_t x = 0;
        ucf->reg_read(uc, id, &x);
        v.push_back(x);
      }
    } else if (arch == ARCH_ARM32) {
      for (int i = 0; i < 17; i++) {
        uint32_t x = 0;
        ucf->reg_read(uc, i < 13 ? UC_ARM_REG_R0 + i : i == 13 ? UC_ARM_REG_SP : i == 14 ? UC_ARM_REG_LR
                                                    : i == 15 ? UC_ARM_REG_PC : UC_ARM_REG_CPSR, &x);
        v.push_back(x);
      }
    } else {
      for (int i = 0; i < 34; i++) {
        uint64_t x = 0;
        ucf->reg_read(uc, i < 29 ? UC_ARM64_REG_X0 + i : i == 29 ? UC_ARM64_REG_X29 : i == 30 ? UC_ARM64_REG_X30
                                                    : i == 31 ? UC_ARM64_REG_SP : i == 32 ? UC_ARM64_REG_PC
                                                    : UC_ARM64_REG_NZCV, &x);
        v.push_back(x);
      }
    }

    return v;
  }

  void setThreadState(const std::vector<uint64_t>& v) override {
    if (arch == ARCH_X86_64) {
      static const int r[] = {UC_X86_REG_RAX, UC_X86_REG_RBX, UC_X86_REG_RCX, UC_X86_REG_RDX, UC_X86_REG_RDI,
                              UC_X86_REG_RSI, UC_X86_REG_RBP, UC_X86_REG_RSP, UC_X86_REG_R8,  UC_X86_REG_R9,
                              UC_X86_REG_R10, UC_X86_REG_R11, UC_X86_REG_R12, UC_X86_REG_R13, UC_X86_REG_R14,
                              UC_X86_REG_R15, UC_X86_REG_RIP, UC_X86_REG_RFLAGS};
      for (size_t i = 0; i < sizeof r / sizeof r[0] && i < v.size(); i++) {
        ucf->reg_write(uc, r[i], &v[i]);
      }
    } else if (arch == ARCH_I386) {
      // Not the segment registers: %gs holds the thread data of the runtime.
      for (int i = 0; i < 11 && i < (int)v.size(); i++) {
        uint32_t x = (uint32_t)v[i];

        if (i != 8) { // ss
          ucf->reg_write(uc, I386_STATE[i], &x);
        }
      }
    } else if (arch == ARCH_ARM32) {
      for (int i = 0; i < 15 && i < (int)v.size(); i++) {
        uint32_t x = (uint32_t)v[i];
        ucf->reg_write(uc, i < 13 ? UC_ARM_REG_R0 + i : i == 13 ? UC_ARM_REG_SP : UC_ARM_REG_LR, &x);
      }

      // The PC first: writing it resets the Thumb state, which the CPSR then sets.
      uint32_t pc = (uint32_t)v[15] & ~1u, cpsr = (uint32_t)v[16];
      ucf->reg_write(uc, UC_ARM_REG_PC, &pc);
      ucf->reg_write(uc, UC_ARM_REG_CPSR, &cpsr);
    } else {
      for (int i = 0; i < 34 && i < (int)v.size(); i++) {
        ucf->reg_write(uc, i < 29 ? UC_ARM64_REG_X0 + i : i == 29 ? UC_ARM64_REG_X29 : i == 30 ? UC_ARM64_REG_X30
                                                     : i == 31 ? UC_ARM64_REG_SP : i == 32 ? UC_ARM64_REG_PC
                                                     : UC_ARM64_REG_NZCV, &v[i]);
      }
    }
  }

  bool takeRestart(uint64_t& pc) override {
    if (!restart) {
      return false;
    }

    pc = restart;
    restart = 0;
    return true;
  }

  bool keepRunningIn(uint64_t lo, uint64_t hi) override {
    keepLo = lo;
    keepHi = hi;
    return true;
  }

  bool run(uint64_t start, uint64_t until, uint64_t timeout_us, uint64_t count, Fault& f) override {
    pending.reset();
    restart = 0;
    badPc = 0;
    hitAt = ~0ull;
    watchType = 0;

    if (skipAt != (start & ~1ull)) {
      skipAt = ~0ull;
    }

    // With a range to keep, the instructions are counted by onCount instead of Unicorn's counter: a run that ends
    // inside the range then goes on in the same uc_emu_start, and not in many short runs of the caller.
    bool own = count && keepLo < keepHi;

    bool changed = setHook(countHook, own, UC_HOOK_CODE, (void*)onCount);
    changed |= setHook(blockHook, kicks && !own, UC_HOOK_BLOCK, (void*)onBlock);

    if (changed) { // the blocks translated before do not call the hooks, or still call the one removed
      ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_TB_FLUSH, 0));
    }

    counted = 0;
    budget = count;

    Timer* t = nullptr;

    if (timeout_us) {
      t = timer();
      std::lock_guard<std::mutex> lk(t->mu);
      t->deadline = std::chrono::steady_clock::now() + std::chrono::microseconds(timeout_us);
      t->armed = true;
      t->cv.notify_one();
    }

    uc_err e = ucf->emu_start(uc, start, until, 0, own ? 0 : count);

    // onInvalidInsn went on many times. Run the instruction after the hint alone: if it is the invalid one, it fails
    // again. If not, the run ends early without a fault, and the caller goes on from there.
    if (hintCheck != ~0ull) {
      if (e == UC_ERR_INSN_INVALID && !pending) {
        // Blocks from a run without a count do not count, and would run on.
        ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_TB_FLUSH, 0));
        e = ucf->emu_start(uc, reg(R_PC), until, 0, 1);
      }

      hintCheck = ~0ull;
      hintResumes = 0;
    }

    // The stop in the hook of a watchpoint undoes the access: the pc is that of the instruction. Run it once more,
    // so that the debugger sees the access done, as on x86.
    if (watchType && e == UC_ERR_OK && !pending) {
      int wt = watchType;
      uint64_t wa = watchAddr, pc = reg(R_PC);
      watchMute = true;

      for (int i = 0; i < 2 && e == UC_ERR_OK && reg(R_PC) == pc; i++) { // kick() can end a run before the instruction
        skipAt = pc & ~1ull;
        e = ucf->emu_start(uc, pc, until, 0, 1);
      }

      watchMute = false;
      watchType = wt;
      watchAddr = wa;
    }

    skipAt = ~0ull;

    if (minMax) {
      minMax->finish(e == UC_ERR_OK && !pending, reg(R_PC));
    }

    if (t) {
      if (t->pid == getpid()) {
        std::lock_guard<std::mutex> lk(t->mu);
        t->armed = false;
      } else {
        timerState = nullptr; // a guest fork() in the run: the thread is the parent's, the child starts its own
      }
    }

    if (pending) {
      std::unique_ptr<Fail> p = std::move(pending);
      throw *p;
    }

    // The TLB entry that Unicorn filled for the access stays, and the next access would not be checked.
    if (e == UC_ERR_READ_PROT || e == UC_ERR_WRITE_PROT || e == UC_ERR_FETCH_PROT) {
      flushTlb();
    }

    if (e != UC_ERR_OK) {
      faultFor(e, f);
      f.addr = e == UC_ERR_INSN_INVALID ? reg(R_PC) & ~1ull : badAddr;
      f.access = e == UC_ERR_READ_UNMAPPED || e == UC_ERR_READ_PROT || e == UC_ERR_READ_UNALIGNED     ? 1
                 : e == UC_ERR_WRITE_UNMAPPED || e == UC_ERR_WRITE_PROT || e == UC_ERR_WRITE_UNALIGNED ? 2
                 : e == UC_ERR_FETCH_UNMAPPED || e == UC_ERR_FETCH_PROT || e == UC_ERR_FETCH_UNALIGNED ? 3
                                                                                                       : 0;

      if (badPc && e != UC_ERR_INSN_INVALID && e != UC_ERR_FETCH_UNMAPPED && e != UC_ERR_FETCH_PROT) {
        setReg(R_PC, badPc);
      }

      return false;
    }

    return true;
  }

  bool setBreakpoint(uint64_t addr, bool on) override {
    auto it = bps.find(addr);

    if (on && it == bps.end()) {
      uc_hook h;

      if (ucf->hook_add(uc, &h, UC_HOOK_CODE, (void*)onBreak, this, addr, addr) != UC_ERR_OK) {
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

  void skipBreakpointOnce(uint64_t addr) override {
    skipAt = addr;
  }

  bool setWatchpoint(uint64_t addr, uint64_t len, int type, bool on) override {
    auto key = std::make_tuple(addr, len, type);
    auto it = wps.find(key);

    if (on && it == wps.end()) {
      uc_hook h;
      int t = (type & 1 ? UC_HOOK_MEM_WRITE : 0) | (type & 2 ? UC_HOOK_MEM_READ : 0);

      if (!len || ucf->hook_add(uc, &h, t, (void*)onWatch, this, addr, addr + len - 1) != UC_ERR_OK) {
        return false;
      }

      wps[key] = h;
    } else if (!on && it != wps.end()) {
      ucf->hook_del(uc, it->second);
      wps.erase(it);
    }

    return true;
  }

  bool watchpointHit(uint64_t& addr, int& type) override {
    addr = watchAddr;
    type = watchType;
    return watchType != 0;
  }

  uint64_t breakpointHit() override {
    return hitAt;
  }

  bool debugReg(const std::string& name, void* buf, size_t n, bool write) override {
    int id = debugRegId(name);

    if (id < 0 || n > 64) {
      return false;
    }

    uint8_t v[64] = {0};

    if (write) {
      memcpy(v, buf, n);

      // Writing the PC of ARM32 resets the Thumb state: keep the CPSR.
      uint32_t cpsr = 0;

      if (arch == ARCH_ARM32 && id == UC_ARM_REG_PC) {
        ucf->reg_read(uc, UC_ARM_REG_CPSR, &cpsr);
      }

      bool ok = ucf->reg_write(uc, id, v) == UC_ERR_OK;

      if (arch == ARCH_ARM32 && id == UC_ARM_REG_PC) {
        ucf->reg_write(uc, UC_ARM_REG_CPSR, &cpsr);
      }

      return ok;
    }

    if (ucf->reg_read(uc, id, v) != UC_ERR_OK) {
      return false;
    }

    memcpy(buf, v, n);
    return true;
  }

  Context contextSave() override {
    uc_context* c = nullptr;

    if (ucf->context_alloc(uc, &c) != UC_ERR_OK || ucf->context_save(uc, c) != UC_ERR_OK) {
      throw Fail(EXIT_INTERNAL, "internal error: contextSave");
    }

    return c;
  }

  void contextRestore(Context c) override {
    ucf->context_restore(uc, (uc_context*)c);
  }

  void contextFree(Context c) override {
    ucf->context_free((uc_context*)c);
  }

private:
  uc_engine* uc = nullptr;
  ArchKind arch;
  CpuOptions opts;
  CpuHandler* handler;
  std::unique_ptr<PointerSigner> signer; // while signatures are checked
  std::unique_ptr<SignedMinMaxFix> minMax; // arm64 and arm64_32
  uint64_t restart = 0;          // arm64_32: low half of a fetch address above 4 GB
  uint64_t hintResumes = 0;      // ARM32: how often onInvalidInsn went on after a hint since the last check in run()
  uint64_t hintCheck = ~0ull;    // the instruction after a hint that run() has to check, ~0: none
  uint64_t badAddr = 0;          // the address of the last invalid memory access (si_addr)
  uint64_t badPc = 0;            // and the pc of the access, 0: none
  std::unique_ptr<Fail> pending; // a Fail raised in a hook: rethrown by run()
  uint64_t keepLo = 0, keepHi = 0; // keepRunningIn
  uc_hook countHook = 0;           // onCount, while a run has a count and a range to keep
  uint64_t counted = 0, budget = 0;
  uc_hook blockHook = 0; // onBlock, in the runs without onCount once kick() is used
  bool kicks = false;    // allowKicks
  std::atomic<bool> kicked{false};

  // Adds or removes a hook. True when something changed.
  bool setHook(uc_hook& h, bool on, int type, void* fn) {
    if (on == (h != 0)) {
      return false;
    }

    if (on) {
      ucf->hook_add(uc, &h, type, fn, this, 1, 0);
    } else {
      ucf->hook_del(uc, h);
      h = 0;
    }

    return true;
  }

  // The time limit of a run: one thread for all runs that sleeps until the deadline of the current one (Unicorn's own
  // timer would start a thread for every run, and runs of a few hundred instructions are common with threads). The
  // thread is detached, and a guest fork() leaves it, with its mutex, to the parent: the child leaks the Timer and
  // starts another one. The destructor tells the thread to end.
  struct Timer {
    std::mutex mu;
    std::condition_variable cv;
    std::chrono::steady_clock::time_point deadline;
    bool armed = false;
    bool quit = false; // the CPU is gone: the thread ends and frees the Timer
    pid_t pid = 0;
  };

  Timer* timerState = nullptr;

  Timer* timer() {
    if (!timerState) {
      Timer* t = new Timer;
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
          } else if (t->cv.wait_until(lk, t->deadline) == std::cv_status::timeout && t->armed &&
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

  static void onBlock(uc_engine* u, uint64_t, uint32_t, void* user) {
    UnicornCpu* c = (UnicornCpu*)user;

    if (c->kicked.load(std::memory_order_relaxed)) {
      c->kicked = false;
      ucf->emu_stop(u);
    }
  }

  static void onCount(uc_engine* u, uint64_t address, uint32_t, void* user) {
    UnicornCpu* c = (UnicornCpu*)user;
    onBlock(u, address, 0, user);

    if (++c->counted > c->budget && (address < c->keepLo || address >= c->keepHi)) {
      ucf->emu_stop(u);
    }
  }

  std::map<uint64_t, uc_hook> bps; // breakpoints of the debugger
  uint64_t skipAt = ~0ull, hitAt = ~0ull;
  std::map<std::tuple<uint64_t, uint64_t, int>, uc_hook> wps; // watchpoints: address, length, type
  uint64_t watchAddr = 0;
  int watchType = 0; // of the access that hit a watchpoint, 0: none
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
          case R_PC:
            return UC_ARM_REG_PC;
          case R_LR:
            return UC_ARM_REG_LR;
          case R_SP:
            return UC_ARM_REG_SP;
          case R_FP:
            return UC_ARM_REG_R7;
          case R_NUM:
            return UC_ARM_REG_R12;
          case R_A0:
          case R_RET:
            return UC_ARM_REG_R0;
          case R_A1:
            return UC_ARM_REG_R1;
          case R_A2:
            return UC_ARM_REG_R2;
          case R_A3:
            return UC_ARM_REG_R3;
          case R_CPSR:
            return UC_ARM_REG_CPSR;
          default:
            break;
        }

        break;
      case ARCH_X86_64:
        switch (r) {
          case R_PC:
            return UC_X86_REG_RIP;
          case R_LR:
          case R_SP:
            return UC_X86_REG_RSP;
          case R_FP:
            return UC_X86_REG_RBP;
          case R_NUM:
          case R_RET:
            return UC_X86_REG_RAX;
          case R_A0:
            return UC_X86_REG_RDI;
          case R_A1:
            return UC_X86_REG_RSI;
          case R_A2:
            return UC_X86_REG_RDX;
          case R_A3:
            return UC_X86_REG_R10;
          case R_A4:
            return UC_X86_REG_R8;
          case R_A5:
            return UC_X86_REG_R9;
          default:
            break;
        }

        break;
      case ARCH_I386: // the registers of macho-runtime/syscalls/sys-i386.S
        switch (r) {
          case R_PC:
            return UC_X86_REG_EIP;
          case R_LR:
          case R_SP:
            return UC_X86_REG_ESP;
          case R_FP:
            return UC_X86_REG_EBP;
          case R_NUM:
          case R_RET:
            return UC_X86_REG_EAX;
          case R_A0:
            return UC_X86_REG_ECX;
          case R_A1:
            return UC_X86_REG_EDX;
          case R_A2:
            return UC_X86_REG_EBX;
          case R_A3:
            return UC_X86_REG_ESI;
          case R_A4:
            return UC_X86_REG_EDI;
          case R_A5:
            return UC_X86_REG_EBP;
          default:
            break;
        }

        break;
      default:
        switch (r) {
          case R_PC:
            return UC_ARM64_REG_PC;
          case R_LR:
            return UC_ARM64_REG_LR;
          case R_SP:
            return UC_ARM64_REG_SP;
          case R_FP:
            return UC_ARM64_REG_X29;
          case R_NUM:
            return UC_ARM64_REG_X16;
          case R_A0:
          case R_RET:
            return UC_ARM64_REG_X0;
          case R_A1:
            return UC_ARM64_REG_X1;
          case R_A2:
            return UC_ARM64_REG_X2;
          case R_A3:
            return UC_ARM64_REG_X3;
          case R_A4:
            return UC_ARM64_REG_X4;
          case R_A5:
            return UC_ARM64_REG_X5;
          default:
            break;
        }
    }

    throw Fail(EXIT_INTERNAL, "internal error: register not available");
  }

  // The Unicorn register of a name of the debugger's target description, -1: none.
  int debugRegId(const std::string& r) {
    auto num = [&](const char* prefix, int count) {
      size_t l = strlen(prefix);

      if (r.compare(0, l, prefix) != 0 || r.size() == l || r.size() > l + 2) {
        return -1;
      }

      int k = 0;

      for (size_t i = l; i < r.size(); i++) {
        if (r[i] < '0' || r[i] > '9') {
          return -1;
        }

        k = k * 10 + (r[i] - '0');
      }

      return k < count ? k : -1;
    };
    int k;

    if (arch == ARCH_ARM64 || arch == ARCH_ARM64_32) {
      if ((k = num("x", 29)) >= 0) {
        return UC_ARM64_REG_X0 + k;
      }

      if ((k = num("v", 32)) >= 0) {
        return UC_ARM64_REG_V0 + k;
      }

      static const struct {
        const char* n;
        int id;
      } t[] = {{"x29", UC_ARM64_REG_X29}, {"x30", UC_ARM64_REG_X30}, {"sp", UC_ARM64_REG_SP},
               {"pc", UC_ARM64_REG_PC},   {"cpsr", UC_ARM64_REG_NZCV}, {"fpsr", UC_ARM64_REG_FPSR},
               {"fpcr", UC_ARM64_REG_FPCR}};

      for (auto& x : t) {
        if (r == x.n) {
          return x.id;
        }
      }

      return -1;
    }

    if (arch == ARCH_ARM32) {
      if ((k = num("r", 13)) >= 0) {
        return UC_ARM_REG_R0 + k;
      }

      if ((k = num("d", 32)) >= 0) {
        return UC_ARM_REG_D0 + k;
      }

      return r == "sp" ? UC_ARM_REG_SP : r == "lr" ? UC_ARM_REG_LR : r == "pc" ? UC_ARM_REG_PC
             : r == "cpsr" ? UC_ARM_REG_CPSR : r == "fpscr" ? UC_ARM_REG_FPSCR : -1;
    }

    if ((k = num("st", 8)) >= 0) {
      return UC_X86_REG_ST0 + k;
    }

    if ((k = num("xmm", arch == ARCH_X86_64 ? 16 : 8)) >= 0) {
      return UC_X86_REG_XMM0 + k;
    }

    if (arch == ARCH_X86_64 && (k = num("r", 16)) >= 8) {
      return UC_X86_REG_R8 + (k - 8);
    }

    static const struct {
      const char* n;
      int id;
    } t64[] = {{"rax", UC_X86_REG_RAX}, {"rbx", UC_X86_REG_RBX}, {"rcx", UC_X86_REG_RCX},
               {"rdx", UC_X86_REG_RDX}, {"rsi", UC_X86_REG_RSI}, {"rdi", UC_X86_REG_RDI},
               {"rbp", UC_X86_REG_RBP}, {"rsp", UC_X86_REG_RSP}, {"rip", UC_X86_REG_RIP}},
      t32[] = {{"eax", UC_X86_REG_EAX}, {"ebx", UC_X86_REG_EBX}, {"ecx", UC_X86_REG_ECX},
               {"edx", UC_X86_REG_EDX}, {"esi", UC_X86_REG_ESI}, {"edi", UC_X86_REG_EDI},
               {"ebp", UC_X86_REG_EBP}, {"esp", UC_X86_REG_ESP}, {"eip", UC_X86_REG_EIP}},
      common[] = {{"eflags", UC_X86_REG_EFLAGS}, {"cs", UC_X86_REG_CS},     {"ss", UC_X86_REG_SS},
                  {"ds", UC_X86_REG_DS},         {"es", UC_X86_REG_ES},     {"fs", UC_X86_REG_FS},
                  {"gs", UC_X86_REG_GS},         {"fctrl", UC_X86_REG_FPCW}, {"fstat", UC_X86_REG_FPSW},
                  {"ftag", UC_X86_REG_FPTAG},    {"fiseg", UC_X86_REG_FCS}, {"fioff", UC_X86_REG_FIP},
                  {"foseg", UC_X86_REG_FDS},     {"fooff", UC_X86_REG_FDP}, {"fop", UC_X86_REG_FOP},
                  {"mxcsr", UC_X86_REG_MXCSR}};

    for (auto& x : arch == ARCH_X86_64 ? t64 : t32) {
      if (r == x.n) {
        return x.id;
      }
    }

    for (auto& x : common) {
      if (r == x.n) {
        return x.id;
      }
    }

    return -1;
  }

  void setModel(const std::string& m) {
    int model = -1;

    if (arch == ARCH_ARM32) {
      if (m == "a7") {
        model = UC_CPU_ARM_CORTEX_A7;
      } else if (m == "a8") {
        model = UC_CPU_ARM_CORTEX_A8;
      } else if (m == "a9") {
        model = UC_CPU_ARM_CORTEX_A9;
      } else if (m == "1176") {
        model = UC_CPU_ARM_1176;
      } else if (m == "a15") {
        model = UC_CPU_ARM_CORTEX_A15;
      }
    } else if (arch == ARCH_I386) {
      if (m == "coreduo") {
        model = UC_CPU_X86_COREDUO;
      } else if (m == "core2duo") {
        model = UC_CPU_X86_CORE2DUO;
      } else if (m == "penryn") {
        model = UC_CPU_X86_PENRYN;
      }
    } else if (arch == ARCH_X86_64) {
      if (m == "haswell") {
        model = UC_CPU_X86_HASWELL;
      } else if (m == "skylake") {
        model = UC_CPU_X86_SKYLAKE_CLIENT;
      } else if (m == "nehalem") {
        model = UC_CPU_X86_NEHALEM;
      } else if (m == "qemu64") {
        model = UC_CPU_X86_QEMU64;
      }
    } else {
      if (m == "max") {
        model = UC_CPU_ARM64_MAX;
      } else if (m == "a72") {
        model = UC_CPU_ARM64_A72;
      } else if (m == "a57") {
        model = UC_CPU_ARM64_A57;
      } else if (m == "a53") {
        model = UC_CPU_ARM64_A53;
      }
    }

    if (model < 0) {
      throw Fail(EXIT_BAD_IMAGE, "--cpu " + m + " is not a processor of this architecture");
    }

    ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_CPU_MODEL, 1), model);
  }

  // The access is undone by the stop; run() then executes the instruction once more.
  static void onWatch(uc_engine* u, uc_mem_type type, uint64_t address, int, int64_t, void* user) {
    UnicornCpu* c = (UnicornCpu*)user;

    if (!c->watchType && !c->watchMute) {
      c->watchType = type == UC_MEM_WRITE ? 1 : 2;
      c->watchAddr = address;
      ucf->emu_stop(u);
    }
  }

  static void onBreak(uc_engine* u, uint64_t address, uint32_t, void* user) {
    UnicornCpu* c = (UnicornCpu*)user;

    if (address == c->skipAt) {
      c->skipAt = ~0ull;
      return;
    }

    if (c->hitAt == ~0ull) {
      c->hitAt = address;
      ucf->emu_stop(u);
    }
  }

  static void onIntr(uc_engine* u, uint32_t intno, void* user) {
    UnicornCpu* c = (UnicornCpu*)user;

    try {
      c->handler->interrupt((int)intno);
    } catch (Fail& e) {
      c->pending.reset(new Fail(e));
      ucf->emu_stop(u);
    }
  }

  static void onMem64(uc_engine* u, uc_mem_type, uint64_t address, int, int64_t, void* user) {
    UnicornCpu* c = (UnicornCpu*)user;

    if ((address & 15) == 0) {
      return;
    }

    uint64_t pc = c->reg(R_PC);
    uint32_t insn;

    if (ucf->mem_read(u, pc, &insn, 4) != UC_ERR_OK) {
      return;
    }

    int need = needsAlignment64(insn);
    if (need && (address & (need - 1))) {
      c->pending.reset(
          new Fail(EXIT_ALIGN_FAULT, fmt("unaligned access to 0x%llx, pc=0x%llx lr=0x%llx",
                                         (unsigned long long)address, (unsigned long long)pc,
                                         (unsigned long long)c->reg(R_LR))));
      ucf->emu_stop(u);
    }
  }

  static void onSyscall(uc_engine* u,
                        void* user) { // x86_64 `syscall` (macho-runtime/syscalls/sys-x86_64.S)
    UnicornCpu* c = (UnicornCpu*)user;

    try {
      c->handler->syscallInsn();
    } catch (Fail& e) {
      c->pending.reset(new Fail(e));
      ucf->emu_stop(u);
    }
  }

  // arm64_32: Clang loads 4 byte constants with an 8 byte ldr and branches to the result (indirect
  // goto). The upper half is not part of the address: the hardware takes 32 bit addresses. Unicorn
  // does not, so a fetch from an address above 4 GB continues at its low half when that is mapped
  // (the run is started again there). Data accesses above 4 GB are still faults.
  static bool onFetchHigh(uc_engine* u, uc_mem_type, uint64_t address, int, int64_t, void* user) {
    UnicornCpu* c = (UnicornCpu*)user;
    uint64_t low = address & 0xffffffffull;

    if ((address >> 32) && low) {
      uint32_t t;

      if (ucf->mem_read(u, low, &t, 4) != UC_ERR_OK) {
        return false;
      }

      c->restart = low;
    }

    return false;
  }

  // Whether the Thumb halfword at ADDR seems to be the second half of a 32-bit instruction. Only a first half is
  // 0xe800 or higher, and an instruction starts after any other halfword, so an odd number of such halfwords in
  // front of ADDR makes it one. Data in the code can mislead this.
  bool endsWideInstruction(uint64_t addr) {
    uint16_t h;
    int n = 0;

    while (n < 64 && addr >= 2 && read(addr -= 2, &h, 2) && h >= 0xe800) {
      n++;
    }

    return n & 1;
  }

  // ARM32: Unicorn 2.1.4 reports the hints YIELD and WFE as invalid instructions. They have already run then, and the
  // pc is that of the next instruction, so the run can go on. An invalid instruction right after a hint looks the
  // same and would come back here for ever. After HINT_RESUMES times, also over several runs, run() finds out which of
  // the two it is. A longer instruction count is not checked: it ends the run, and --max-insns has to stay exact.
  static constexpr uint64_t HINT_RESUMES = 1 << 20;

  static bool onInvalidInsn(uc_engine*, void* user) {
    UnicornCpu* c = (UnicornCpu*)user;
    uint64_t pc = c->reg(R_PC);
    uint64_t addr = pc & ~1ull;

    bool secondHalf = false; // the halfword at addr - 2 seems to end a 32-bit instruction

    if (pc & 1) { // Thumb, hint 1 (YIELD) or 2 (WFE): 1011 1111 <hint> 0000, or the 32-bit form f3af 800<hint>
      uint16_t h, first;

      if (addr < 2 || !c->read(addr - 2, &h, 2)) {
        return false;
      }

      if (h == 0x8001 || h == 0x8002) {
        if (addr < 4 || !c->read(addr - 4, &first, 2) || first != 0xf3af) {
          return false;
        }
      } else if (h == 0xbf10 || h == 0xbf20) {
        secondHalf = c->endsWideInstruction(addr - 2);
      } else {
        return false;
      }
    } else { // ARM, any condition: cccc 0011 0010 0000 1111 0000 0000 000x, x 1 (YIELD) or 2 (WFE)
      uint32_t w, base;

      if (addr < 4 || !c->read(addr - 4, &w, 4) ||
          ((base = w & 0x0fffffffu) != 0x0320f001u && base != 0x0320f002u)) {
        return false;
      }
    }

    if (addr == c->hintCheck) {
      return false;
    }

    // A doubtful hint is checked at once.
    if (c->budget > HINT_RESUMES || (!secondHalf && ++c->hintResumes < HINT_RESUMES)) {
      return true;
    }

    c->hintCheck = addr;
    return false;
  }

  static void onMem32(uc_engine* u, uc_mem_type, uint64_t address, int, int64_t, void* user) {
    UnicornCpu* c = (UnicornCpu*)user;

    if ((address & 31) == 0) {
      return;
    }

    uint32_t pc, cpsr;
    ucf->reg_read(u, UC_ARM_REG_PC, &pc);
    ucf->reg_read(u, UC_ARM_REG_CPSR, &cpsr);
    uint8_t b[4];

    if (ucf->mem_read(u, pc, b, 4) != UC_ERR_OK) {
      return;
    }

    int hint, rn = 0;
    int need = needsAlignment32(b, cpsr & 0x20, hint, rn);
    uint32_t lr;
    ucf->reg_read(u, UC_ARM_REG_LR, &lr);

    if (hint) {
      uint32_t base;

      if (rn < 13) {
        ucf->reg_read(u, UC_ARM_REG_R0 + rn, &base);
      } else if (rn == 13) {
        ucf->reg_read(u, UC_ARM_REG_SP, &base);
      } else if (rn == 14) {
        base = lr;
      } else {
        base = pc;
      }

      if (base & (hint - 1)) {
        c->pending.reset(new Fail(
            EXIT_ALIGN_FAULT,
            fmt("alignment hint of %d bytes, base register r%d = 0x%08x, pc=0x%08x lr=0x%08x", hint,
                rn, base, pc, lr)));
        ucf->emu_stop(u);
      }

      return;
    }

    if (need && (address & (need - 1))) {
      c->pending.reset(
          new Fail(EXIT_ALIGN_FAULT, fmt("unaligned access to 0x%08x, pc=0x%08x lr=0x%08x",
                                         (unsigned)address, pc, lr)));
      ucf->emu_stop(u);
    }
  }

  // After the error, the PC of ARM32 is that of the start of the translated block, not of the faulting
  // instruction: the hook sees the right one.
  static bool onInvalid(uc_engine*, uc_mem_type type, uint64_t address, int size, int64_t, void* user) {
    UnicornCpu* c = (UnicornCpu*)user;

    if ((type == UC_MEM_READ_UNMAPPED || type == UC_MEM_WRITE_UNMAPPED || type == UC_MEM_FETCH_UNMAPPED) &&
        c->lazyTouch(address, size > 0 ? (uint64_t)size : 1)) {
      return true; // the access runs again
    }

    c->badAddr = address;
    c->badPc = c->reg(R_PC);
    return false;
  }

  void addHooks() {
    uc_hook h;
    ucf->hook_add(uc, &h, UC_HOOK_INTR, (void*)onIntr, this, 1, 0);
    ucf->hook_add(uc, &h, UC_HOOK_MEM_INVALID, (void*)onInvalid, this, 1, 0);

    if (arch == ARCH_X86_64) {
      ucf->hook_add(uc, &h, UC_HOOK_INSN, (void*)onSyscall, this, 1, 0, UC_X86_INS_SYSCALL);
    }

    if (arch == ARCH_ARM64_32) {
      ucf->hook_add(uc, &h, UC_HOOK_MEM_FETCH_UNMAPPED, (void*)onFetchHigh, this, 1, 0);
    }

    if (arch == ARCH_ARM32) {
      ucf->hook_add(uc, &h, UC_HOOK_INSN_INVALID, (void*)onInvalidInsn, this, 1, 0);
    }

    if (opts.checkAlign && (arch == ARCH_ARM64 || arch == ARCH_ARM64_32)) {
      ucf->hook_add(uc, &h, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, (void*)onMem64, this, 1, 0);
    } else if (opts.checkAlign && arch == ARCH_ARM32) {
      ucf->hook_add(uc, &h, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, (void*)onMem32, this, 1, 0);
    }
  }
};

} // namespace

std::unique_ptr<Cpu> makeUnicornCpu(ArchKind arch, const CpuOptions& o, CpuHandler* h) {
  ucf = loadUnicorn();
  return std::unique_ptr<Cpu>(new UnicornCpu(arch, o, h));
}
