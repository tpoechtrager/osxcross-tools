// The experimental dynarmic backend (make DYNARMIC=1, --dynarmic): arm64 programs on x86_64 Linux, with green threads
// only. See docs/development/loader/dynarmic.md.
#include <atomic>
#include <cstring>
#include <ctime>
#include <iterator>
#include <map>
#include <optional>
#include <sys/mman.h>
#include <sys/shm.h>
#include <dynarmic/interface/A64/a64.h>
#include <dynarmic/interface/exclusive_monitor.h>
#include "cpu/cpu.h"
#include "ptrauth.h"

namespace A64 = Dynarmic::A64;
using Dynarmic::HaltReason;

namespace {

// The guest addresses 0 to 2^46 are one reservation of the host without access. An access of translated code is one
// host instruction on base + address. Where the host page does not allow it, dynarmic catches the SIGSEGV and calls
// the memory callback, which finds out whether the guest may do the access. It also calls it for addresses above 2^46,
// so only atomics (see below) can reach the memory of the loader.
const int ArenaBits = 46;
const uint64_t ArenaSize = 1ull << ArenaBits, PageSize = 4096;
static_assert(ArenaSize == DynarmicMemoryEnd, "the reservation and DynarmicMemoryEnd differ");

void* reserveArena() {
  return mmap(nullptr, ArenaSize, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
}

// The loader looks for signals, the time limit and the end of a time slice after this many instructions at the latest:
// linked blocks count instructions, but do not see HaltExecution.
const uint64_t MaxSlice = 1 << 20;

// After the end of a time slice inside the C library (keepRunningIn).
const unsigned MaxSteps = 4096;

enum Access { Read = 1, Write = 2, Fetch = 3 }; // Fault::access

class DynarmicCpu : public Cpu, private A64::UserCallbacks {
public:
  explicit DynarmicCpu(CpuHandler* h) : handler(h) {
    void* p = reserveArena();

    if (p == MAP_FAILED) {
      throw Fail(EXIT_INTERNAL, fmt("--dynarmic: cannot reserve 64 TB of address space: %s", strerror(errno)));
    }

    base = (uint8_t*)p;

    start(false);
  }

  // SIGNED: the program is an arm64e one with checked pointers. Before the program runs: the registers start again.
  void start(bool withSignatures) {
    checked = withSignatures;

    A64::UserConfig c{this};
    c.global_monitor = &monitor;
    c.tpidr_el0 = &tpidr;
    c.tpidrro_el0 = &tpidrro;
    c.fastmem_pointer = (uintptr_t)base;
    c.fastmem_address_space_bits = ArenaBits;
    c.silently_mirror_fastmem = false;
    // Inline atomics do not check the address: one between 2^46 and 2^47 can hit the memory of the loader. But without
    // them, casp gets a wrong address when dynarmic runs out of host registers.
    c.fastmem_atomics = true;
    c.recompile_on_atomic_fastmem_failure = true;
    // A misaligned store-exclusive has to fault, which only the callback notices.
    c.fastmem_exclusive_access = false;
    // The registers are those before the instruction when an access faults.
    c.check_halt_on_memory_access = true;
    c.check_halt_on_indirect_branch = true;
    c.halt_check_all_links = true;
    c.flags_look_ahead = false;
    c.flags_undefined_across_calls = false;
    // Crashes together with shared_translations.
    c.enable_cycle_counting = true;
    c.define_unpredictable_behaviour = true;
    // Without checked pointers, the instructions of pointer authentication do nothing. Otherwise dynarmic leaves them
    // to InterpreterFallback. It has pacga itself.
    c.ptrauth_address_keys_disabled = !checked;
    c.ptrauth_address_layout = A64::PAuthAddressLayout{ptrauth::AddressBits, false, true};
    c.ptrauth_generic_key = {{0x636920d871574e69ull, 0x0801f2e2858efc16ull}};
    // The timebase of Apple's CPUs.
    c.cntfrq_el0 = 24000000;
    c.wall_clock_cntpct = true;
    jit.emplace(c);
  }

  bool enablePtrauth() override {
    start(true);
    return true;
  }

  bool checksPointers() const override {
    return checked;
  }

  uint64_t stripPointer(uint64_t p) const override {
    return checked ? p & ptrauth::Address : p;
  }

  void writeAuthPointers(const std::vector<AuthPointer>& pointers) override {
    for (const AuthPointer& p : pointers) {
      const uint64_t modifier =
          p.addressDiversity ? (p.addr & 0xffffffffffffull) | (uint64_t)p.diversity << 48 : p.diversity;
      writeWord(p.addr, checked ? ptrauth::sign(p.value, modifier, (ptrauth::Key)p.key) : p.value, 8);
    }
  }

  // ---- memory ----
  bool map(uint64_t addr, uint64_t size, int prot) override {
    return place(addr, size, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, {.anonymous = true});
  }

  bool mapShared(uint64_t addr, uint64_t size, int prot) override {
    return place(addr, size, prot, MAP_SHARED | MAP_ANONYMOUS | MAP_NORESERVE, {.shared = true});
  }

  bool mapFile(uint64_t addr, uint64_t size, int prot, const Bytes& d, uint64_t off, uint64_t filesize,
               bool guestWrites) override {
    const uint64_t fileOffset = d.fileOff() + off;

    if (!d.mapped() || filesize > size || off + filesize > d.size() || fileOffset % PageSize) {
      return Memory::mapFile(addr, size, prot, d, off, filesize, guestWrites);
    }

    if (!place(addr, size, MEM_R | MEM_W, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, {})) {
      return false;
    }

    // A mapping of a part of a page would show the file behind FILESIZE.
    const uint64_t whole = filesize & ~(PageSize - 1);

    if (whole && mmap(base + addr, whole, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, d.fd(),
                      (off_t)fileOffset) == MAP_FAILED) {
      unmap(addr, size);
      return false;
    }

    memcpy(base + addr + whole, d.data() + off + whole, filesize - whole);
    return protect(addr, size, prot);
  }

  bool mapHostFile(uint64_t addr, uint64_t size, int prot, int fd, uint64_t off, uint64_t filebytes,
                   bool writable) override {
    if (off % PageSize || !place(addr, size, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
                                 {.shared = true, .readOnly = !writable})) {
      return false;
    }

    const uint64_t n = std::min(size, roundup(filebytes, PageSize));

    if (n && mmap(base + addr, n, hostProt(prot), MAP_SHARED | MAP_FIXED, fd, (off_t)off) == MAP_FAILED) {
      unmap(addr, size);
      return false;
    }

    return true;
  }

  bool mapShm(uint64_t addr, uint64_t size, int prot, int shmid, uint64_t shmbytes, bool readOnly) override {
    if (shmbytes > size ||
        !place(addr, size, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, {.shared = true, .readOnly = readOnly})) {
      return false;
    }

    if (shmat(shmid, base + addr, SHM_REMAP | (readOnly ? SHM_RDONLY : 0)) == (void*)-1 ||
        mprotect(base + addr, size, hostProt(prot)) != 0) {
      unmap(addr, size);
      return false;
    }

    return true;
  }

  bool isShared(uint64_t addr) const override {
    auto it = find(addr);
    return it != regions.end() && it->second.shared;
  }

  bool protect(uint64_t addr, uint64_t size, int prot) override {
    if (!covered(addr, size)) {
      return false;
    }

    split(addr);
    split(addr + size);

    for (auto it = regions.find(addr); it != regions.end() && it->first < addr + size; ++it) {
      if ((it->second.prot | prot) & MEM_X) {
        codeChanged(it->first, it->second.end - it->first);
      }

      it->second.prot = prot;
    }

    return mprotect(base + addr, size, hostProt(prot)) == 0;
  }

  bool unmap(uint64_t addr, uint64_t size) override {
    if (!covered(addr, size)) {
      return false;
    }

    split(addr);
    split(addr + size);

    for (auto it = regions.find(addr); it != regions.end() && it->first < addr + size;) {
      if (it->second.prot & MEM_X) {
        codeChanged(it->first, it->second.end - it->first);
      }

      it = regions.erase(it);
    }

    last = regions.end();
    // This also detaches a System V segment.
    return mmap(base + addr, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0) !=
           MAP_FAILED;
  }

  bool read(uint64_t addr, void* buf, size_t n) override {
    return copy(addr, n, false, [&](uint8_t* p, size_t done, size_t k) { memcpy((uint8_t*)buf + done, p, k); });
  }

  bool write(uint64_t addr, const void* buf, size_t n) override {
    return copy(addr, n, true, [&](uint8_t* p, size_t done, size_t k) { memcpy(p, (const uint8_t*)buf + done, k); });
  }

  uint8_t* hostPtr(uint64_t addr, size_t n, bool write) override {
    return allowed(addr, n, write ? MEM_W : MEM_R | MEM_W) ? base + addr : nullptr;
  }

  bool discard(uint64_t addr, uint64_t size) override {
    if (!covered(addr, size)) {
      return false;
    }

    for (auto it = find(addr); it != regions.end() && it->first < addr + size; ++it) {
      if (!it->second.anonymous) {
        return Memory::discard(addr, size);
      }
    }

    return madvise(base + addr, size, MADV_DONTNEED) == 0;
  }

  uint64_t highestAddress() const override {
    return ArenaSize;
  }

  bool region(uint64_t addr, uint64_t* start, uint64_t* end, int* prot) override {
    auto it = find(addr);

    if (it == regions.end() && (it = regions.upper_bound(addr)) == regions.end()) {
      return false;
    }

    *start = it->first;
    *end = it->second.end;
    *prot = it->second.prot;
    return true;
  }

  void codeChanged(uint64_t addr, uint64_t size) override {
    if (addr + size > addr) {
      jit->InvalidateCacheRange(addr, size);
    }
  }

  // ---- registers ----
  uint64_t reg(Reg r) override {
    return r == R_PC ? jit->GetPC() : r == R_SP ? jit->GetSP() : jit->GetRegister(number(r));
  }

  void setReg(Reg r, uint64_t v) override {
    if (r == R_PC) {
      jit->SetPC(v);
    } else if (r == R_SP) {
      jit->SetSP(v);
    } else {
      jit->SetRegister(number(r), v);
    }
  }

  void initState() override {}

  std::vector<uint64_t> threadState() override {
    const auto x = jit->GetRegisters();
    std::vector<uint64_t> v(x.begin(), x.end());

    v.insert(v.end(), {jit->GetSP(), jit->GetPC(), jit->GetPstate() & 0xf0000000});
    return v;
  }

  void setThreadState(const std::vector<uint64_t>& v) override {
    for (size_t i = 0; i < v.size() && i < 34; i++) {
      if (i < 31) {
        jit->SetRegister(i, v[i]);
      } else if (i == 31) {
        jit->SetSP(v[i]);
      } else if (i == 32) {
        jit->SetPC(v[i]);
      } else {
        jit->SetPstate((uint32_t)v[i] & 0xf0000000);
      }
    }
  }

  struct State {
    std::array<uint64_t, 31> x;
    std::array<A64::Vector, 32> v;
    uint64_t sp, pc, tpidr;
    uint32_t pstate, fpcr, fpsr;
  };

  Context contextSave() override {
    return new State{jit->GetRegisters(), jit->GetVectors(), jit->GetSP(),   jit->GetPC(),
                     tpidr,               jit->GetPstate(),  jit->GetFpcr(), jit->GetFpsr()};
  }

  void contextRestore(Context c) override {
    const State& s = *(const State*)c;

    jit->SetRegisters(s.x);
    jit->SetVectors(s.v);
    jit->SetSP(s.sp);
    jit->SetPC(s.pc);
    jit->SetPstate(s.pstate);
    jit->SetFpcr(s.fpcr);
    jit->SetFpsr(s.fpsr);
    tpidr = s.tpidr;
  }

  void contextFree(Context c) override {
    delete (State*)c;
  }

  // ---- running ----
  void stop() override {
    stopped = true;
    jit->HaltExecution(HaltReason::UserDefined1);
  }

  void kick() override {
    kicked = true;
  }

  bool keepRunningIn(uint64_t lo, uint64_t hi) override {
    keepLo = lo;
    keepHi = hi;
    return true;
  }

  bool run(uint64_t start, uint64_t until, uint64_t timeoutUs, uint64_t count, Fault& f) override {
    const uint64_t deadline = timeoutUs ? nowNs() + timeoutUs * 1000 : ~0ull;

    stopped = false;
    fault.reset();
    pending.reset();
    left = count ? count : ~0ull;
    jit->SetPC(start);

    for (unsigned steps = 0; !stopped && !kicked.exchange(false) && jit->GetPC() != until && nowNs() < deadline;) {
      if (left && count != 1) {
        jit->Run();
      } else if (left) {
        left = 0;
        jit->Step();
      } else if (count != 1 && jit->GetPC() >= keepLo && jit->GetPC() < keepHi) {
        // A run ends at the end of a block, and the blocks that call the library end inside it: look at every
        // instruction. Let a call that takes longer run on for a while.
        if (++steps % MaxSteps) {
          jit->Step();
        } else {
          left = MaxSteps;
        }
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

private:
  struct Region {
    uint64_t end = 0;
    int prot = 0;
    bool shared = false;    // with other processes
    bool readOnly = false;  // the host pages can never be written
    bool anonymous = false; // private memory without a file
  };

  typedef std::map<uint64_t, Region> Regions;

  CpuHandler* handler;
  uint8_t* base; // of the reservation, which stays until the process ends
  Regions regions;
  mutable Regions::const_iterator last = regions.end(); // the result of the last find()
  Dynarmic::ExclusiveMonitor monitor{1};
  uint64_t tpidr = 0, tpidrro = 0;
  bool checked = false; // the signatures of pointers
  std::optional<A64::Jit> jit;

  // Of the current run:
  uint64_t left = 0; // instructions
  bool stopped = false;
  uint64_t keepLo = 0, keepHi = 0; // keepRunningIn
  std::optional<Fault> fault;
  std::unique_ptr<Fail> pending; // of the handler, rethrown by run()
  std::atomic<bool> kicked{false};

  static uint64_t nowNs() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000 + (uint64_t)t.tv_nsec;
  }

  static size_t number(Reg r) {
    switch (r) {
      case R_LR:
        return 30;
      case R_FP:
        return 29;
      case R_NUM:
        return 16;
      case R_A0:
      case R_RET:
        return 0;
      case R_A1:
      case R_A2:
      case R_A3:
      case R_A4:
      case R_A5:
        return 1 + (size_t)(r - R_A1);
      default:
        throw Fail(EXIT_INTERNAL, "internal error: register not available");
    }
  }

  // Never executable: the host runs only the translation. A page that the guest may only execute is not readable, as
  // with Unicorn.
  static int hostProt(int prot) {
    return (prot & (MEM_R | MEM_W) ? PROT_READ : 0) | (prot & MEM_W ? PROT_WRITE : 0);
  }

  // ---- regions ----
  Regions::const_iterator find(uint64_t addr) const {
    if (last != regions.end() && addr >= last->first && addr < last->second.end) {
      return last;
    }

    auto it = regions.upper_bound(addr);
    return last = it == regions.begin() || addr >= (--it)->second.end ? regions.end() : it;
  }

  // Whether [addr, addr + n) is mapped and every page has one of the rights PROT (0: any page will do). BAD: the first
  // byte for which that is not so.
  bool allowed(uint64_t addr, uint64_t n, int prot, uint64_t* bad = nullptr) const {
    for (uint64_t a = addr, k = n; k;) {
      auto it = find(a);

      if (it == regions.end() || (prot && !(it->second.prot & prot))) {
        if (bad) {
          *bad = a;
        }

        return false;
      }

      const uint64_t part = std::min(k, it->second.end - a);
      a += part;
      k -= part;
    }

    return true;
  }

  bool covered(uint64_t addr, uint64_t size) const {
    return size && !(addr % PageSize) && !(size % PageSize) && allowed(addr, size, 0);
  }

  // A region that contains ADDR starts there from now on.
  void split(uint64_t addr) {
    auto it = find(addr);

    if (it != regions.end() && it->first < addr) {
      const Region upper = it->second;
      regions[it->first].end = addr;
      regions[addr] = upper;
    }

    last = regions.end();
  }

  bool place(uint64_t addr, uint64_t size, int prot, int flags, Region r) {
    if (!size || addr % PageSize || size % PageSize || addr > ArenaSize || size > ArenaSize - addr) {
      return false;
    }

    auto next = regions.lower_bound(addr);

    if ((next != regions.end() && next->first < addr + size) || find(addr) != regions.end() ||
        mmap(base + addr, size, hostProt(prot), flags | MAP_FIXED, -1, 0) == MAP_FAILED) {
      return false;
    }

    r.end = addr + size;
    r.prot = prot;
    regions[addr] = r;

    // A block that ran into the unmapped page ends with a fault there.
    if (prot & MEM_X) {
      codeChanged(addr, size);
    }

    return true;
  }

  // The loader ignores the protection of the guest: it is lifted meanwhile. No thread of the guest runs then.
  template <class F> bool copy(uint64_t addr, size_t n, bool write, F fn) {
    if (!allowed(addr, n, 0)) {
      return false;
    }

    for (uint64_t a = addr; write && a < addr + n; a = find(a)->second.end) {
      if (find(a)->second.readOnly) {
        return false;
      }
    }

    for (size_t done = 0; done < n;) {
      const uint64_t a = addr + done;
      const Region& r = find(a)->second;
      const size_t k = (size_t)std::min<uint64_t>(n - done, r.end - a);
      const int have = hostProt(r.prot), need = write ? PROT_READ | PROT_WRITE : PROT_READ;
      const uint64_t lo = a & ~(PageSize - 1), hi = roundup(a + k, PageSize);
      const bool lift = (have & need) != need;

      if (lift && mprotect(base + lo, hi - lo, need) != 0) {
        return false;
      }

      fn(base + a, done, k);

      if (lift) {
        mprotect(base + lo, hi - lo, have);
      }

      if (write && r.prot & MEM_X) {
        codeChanged(a, k);
      }

      done += k;
    }

    return true;
  }

  // ---- called by dynarmic ----

  // The program does ACCESS to BAD, which is not allowed. The current run ends, with the pc at the instruction.
  void raise(uint64_t bad, Access access) {
    if (fault) {
      return;
    }

    static const char* const unmapped[] = {"read from unmapped memory", "write to unmapped memory",
                                           "instruction fetch from unmapped memory"};
    static const char* const denied[] = {"read from protected memory", "write to read-only memory",
                                         "instruction fetch from non-executable memory"};
    static const int codes[] = {EXIT_READ_FAULT, EXIT_WRITE_FAULT, EXIT_FETCH_FAULT};
    const bool mapped = find(bad) != regions.end();

    // The signals of xnu: SIGSEGV (SEGV_MAPERR), SIGBUS (BUS_ADRERR).
    fault.emplace();
    fault->code = mapped ? EXIT_PROT_FAULT : codes[access - 1];
    fault->text = mapped ? denied[access - 1] : unmapped[access - 1];
    fault->sig = mapped ? 10 : 11;
    fault->sigCode = mapped ? 2 : 1;
    fault->addr = bad;
    fault->access = access;
    jit->HaltExecution(HaltReason::MemoryAbort);
  }

  // dynarmic may access the second register of a pair first. The CPU reports the first address that is not allowed.
  void firstOfPair(Fault& f) {
    uint32_t insn;

    if (f.access == Fetch || f.code == EXIT_ALIGN_FAULT || !read(jit->GetPC(), &insn, 4) ||
        (insn >> 25 & 0x1d) != 0x14) { // ldp, stp, ldnp, stnp of general or vector registers
      return;
    }

    const bool vector = insn >> 26 & 1, post = (insn >> 23 & 3) == 1;
    const uint32_t opc = insn >> 30;
    const int size = vector ? 4 << opc : opc == 2 ? 8 : 4;
    const int64_t offset = (int64_t)((int32_t)(insn << 10) >> 25) * size;
    const uint64_t addr = jit->GetRegister(insn >> 5 & 31) + (post ? 0 : (uint64_t)offset);
    uint64_t bad;

    if (!allowed(addr, 2 * (uint64_t)size, f.access == Write ? MEM_W : MEM_R | MEM_W, &bad) && bad != f.addr) {
      fault.reset();
      raise(bad, (Access)f.access);
      jit->ClearHalt(HaltReason::MemoryAbort);
      f = *fault;
      fault.reset();
    }
  }

  // The CPU ignores the top byte of a data address.
  static uint64_t untagged(uint64_t addr) {
    return addr & ~ptrauth::Tag;
  }

  template <class T> T load(uint64_t tagged) {
    const uint64_t addr = untagged(tagged);
    T v{};
    uint64_t bad;

    if (allowed(addr, sizeof v, MEM_R | MEM_W, &bad)) {
      memcpy(&v, base + addr, sizeof v);
    } else {
      raise(bad | (tagged & ptrauth::Tag), Read);
    }

    return v;
  }

  template <class T> void store(uint64_t tagged, const T& v) {
    const uint64_t addr = untagged(tagged);
    uint64_t bad;

    if (allowed(addr, sizeof v, MEM_W, &bad)) {
      memcpy(base + addr, &v, sizeof v);
    } else {
      raise(bad | (tagged & ptrauth::Tag), Write);
    }
  }

  // T is an integer: also the 16 bytes of a casp go through cmpxchg16b in one piece (-mcx16).
  template <class T> bool exchange(uint64_t tagged, T& expected, T desired) {
    const uint64_t addr = untagged(tagged);
    uint64_t bad;

    if (!allowed(addr, sizeof(T), MEM_W, &bad)) {
      raise(bad | (tagged & ptrauth::Tag), Write);
      return false;
    }

    // Also what Apple's CPUs can do with an address that is not a multiple of the size. cmpxchg16b needs that.
    if (sizeof(T) == 16 ? addr % 16 : addr % 16 + sizeof(T) > 16) {
      misaligned(addr);
      return false;
    }

    const T want = expected;
    expected = __sync_val_compare_and_swap((T*)(base + addr), want, desired);
    return expected == want;
  }

  void misaligned(uint64_t addr) {
    raise(addr, Write);
    fault->code = EXIT_ALIGN_FAULT;
    fault->text = "data abort (alignment fault of an exclusive or ordered access)";
    fault->sig = 10;
    fault->sigCode = 1;
  }

  template <class T, class V> bool storeExclusive(uint64_t addr, V value, V expected) {
    if (addr % sizeof(V)) {
      misaligned(addr);
      return false;
    }

    T e, d;
    memcpy(&e, &expected, sizeof e);
    memcpy(&d, &value, sizeof d);
    return exchange(addr, e, d);
  }

  std::optional<uint32_t> MemoryReadCode(uint64_t addr) override {
    uint32_t insn;

    if (addr % 4 || !allowed(addr, 4, MEM_X) || !read(addr, &insn, 4)) {
      return std::nullopt;
    }

    return checked ? ptrauth::withoutHint(insn) : insn;
  }

  uint8_t MemoryRead8(uint64_t a) override {
    return load<uint8_t>(a);
  }

  uint16_t MemoryRead16(uint64_t a) override {
    return load<uint16_t>(a);
  }

  uint32_t MemoryRead32(uint64_t a) override {
    return load<uint32_t>(a);
  }

  uint64_t MemoryRead64(uint64_t a) override {
    return load<uint64_t>(a);
  }

  A64::Vector MemoryRead128(uint64_t a) override {
    return load<A64::Vector>(a);
  }

  void MemoryWrite8(uint64_t a, uint8_t v) override {
    store(a, v);
  }

  void MemoryWrite16(uint64_t a, uint16_t v) override {
    store(a, v);
  }

  void MemoryWrite32(uint64_t a, uint32_t v) override {
    store(a, v);
  }

  void MemoryWrite64(uint64_t a, uint64_t v) override {
    store(a, v);
  }

  void MemoryWrite128(uint64_t a, A64::Vector v) override {
    store(a, v);
  }

  bool MemoryWriteExclusive8(uint64_t a, uint8_t v, uint8_t expected) override {
    return storeExclusive<uint8_t>(a, v, expected);
  }

  bool MemoryWriteExclusive16(uint64_t a, uint16_t v, uint16_t expected) override {
    return storeExclusive<uint16_t>(a, v, expected);
  }

  bool MemoryWriteExclusive32(uint64_t a, uint32_t v, uint32_t expected) override {
    return storeExclusive<uint32_t>(a, v, expected);
  }

  bool MemoryWriteExclusive64(uint64_t a, uint64_t v, uint64_t expected) override {
    return storeExclusive<uint64_t>(a, v, expected);
  }

  bool MemoryWriteExclusive128(uint64_t a, A64::Vector v, A64::Vector expected) override {
    return storeExclusive<unsigned __int128>(a, v, expected);
  }

  A64::AtomicCompareExchangeResult MemoryAtomicCompareExchange(uint64_t addr, size_t size, void* expected,
                                                               const void* desired) override {
    bool ok = false;

    switch (size) {
      case 1:
        ok = exchange(addr, *(uint8_t*)expected, *(const uint8_t*)desired);
        break;
      case 2:
        ok = exchange(addr, *(uint16_t*)expected, *(const uint16_t*)desired);
        break;
      case 4:
        ok = exchange(addr, *(uint32_t*)expected, *(const uint32_t*)desired);
        break;
      case 8:
        ok = exchange(addr, *(uint64_t*)expected, *(const uint64_t*)desired);
        break;
      default: {
        unsigned __int128 e, d;
        memcpy(&e, expected, sizeof e);
        memcpy(&d, desired, sizeof d);
        ok = exchange(addr, e, d);
        memcpy(expected, &e, sizeof e);
      }
    }

    return fault ? A64::AtomicCompareExchangeResult::Abort
           : ok  ? A64::AtomicCompareExchangeResult::Exchanged
                 : A64::AtomicCompareExchangeResult::Mismatch;
  }

  // The exception numbers of Machine::interrupt.
  void interrupt(int number) {
    try {
      handler->interrupt(number);
    } catch (Fail& e) {
      pending.reset(new Fail(e));
      stop();
    }
  }

  void CallSVC(uint32_t) override {
    interrupt(2);
  }

  void ExceptionRaised(uint64_t pc, A64::Exception e) override {
    jit->SetPC(pc); // dynarmic has set the next one

    if (e == A64::Exception::NoExecuteFault) {
      if (checked) {
        jit->SetPC(pc = ptrauth::faultAddress(pc));
      }

      raise(pc, Fetch);
    } else {
      interrupt(e == A64::Exception::Breakpoint ? 7 : 1);
    }
  }

  // An undefined instruction, or one that dynarmic does not implement: it does not tell them apart.
  void InterpreterFallback(uint64_t pc, size_t) override {
    jit->SetPC(pc);

    if (checked && authenticate(pc)) {
      return;
    }

    interrupt(1);
  }

  uint64_t regOrSp(uint32_t number) const {
    return number == 31 ? jit->GetSP() : jit->GetRegister(number);
  }

  uint64_t regOrZero(uint32_t number) const {
    return number == 31 ? 0 : jit->GetRegister(number);
  }

  void setRegOrZero(uint32_t number, uint64_t v) {
    if (number != 31) {
      jit->SetRegister(number, v);
    }
  }

  // Runs the instruction of pointer authentication at PC. False if it is another one.
  bool authenticate(uint64_t pc) {
    uint32_t insn;

    if (!read(pc, &insn, 4)) {
      return false;
    }

    insn = ptrauth::withoutHint(insn);
    const uint32_t n = insn >> 5 & 31, d = insn & 31;

    if ((insn & 0xffffc000) == 0xdac10000) { // pacia ... autdb, and with bit 13 the modifier zero
      const bool zero = insn >> 13 & 1;
      const auto key = (ptrauth::Key)(insn >> 10 & 3);

      if (zero && n != 31) {
        return false;
      }

      const uint64_t modifier = zero ? 0 : regOrSp(n), v = regOrZero(d);
      setRegOrZero(d, insn >> 12 & 1 ? ptrauth::authenticate(v, modifier, key) : ptrauth::sign(v, modifier, key));
      jit->SetPC(pc + 4);
      return true;
    }

    if ((insn & 0xff200400) == 0xf8200400) { // ldraa, ldrab
      const auto key = insn >> 23 & 1 ? ptrauth::DB : ptrauth::DA;
      const int64_t offset = ((int64_t)(insn >> 22 & 1) * -512 + (insn >> 12 & 511)) * 8;
      const uint64_t address = ptrauth::authenticate(regOrSp(n), 0, key) + (uint64_t)offset;
      const uint64_t v = load<uint64_t>(address);

      if (fault) {
        return true;
      }

      if (insn >> 11 & 1) { // pre-index
        if (n == 31) {
          jit->SetSP(address);
        } else {
          jit->SetRegister(n, address);
        }
      }

      setRegOrZero(d, v);
      jit->SetPC(pc + 4);
      return true;
    }

    const bool ret = (insn & 0xfffffbff) == 0xd65f0bff, zero = !(insn >> 24 & 1);

    // braa, blraa and the forms without a modifier (braaz: bit 24 is clear, and Rm is 31), retaa
    if (!ret && ((insn & 0xfedff800) != 0xd61f0800 || (zero && d != 31))) {
      return false;
    }

    const uint64_t modifier = ret ? jit->GetSP() : zero ? 0 : regOrSp(d);
    const uint64_t target = ptrauth::authenticate(ret ? jit->GetRegister(30) : regOrZero(n), modifier,
                                                  insn >> 10 & 1 ? ptrauth::IB : ptrauth::IA);

    if (!ret && insn >> 21 & 1) { // blr
      jit->SetRegister(30, pc + 4);
    }

    jit->SetPC(target);
    return true;
  }

  void InstructionCacheOperationRaised(A64::InstructionCacheOperation op, uint64_t addr) override {
    if (op == A64::InstructionCacheOperation::InvalidateByVAToPoU) {
      codeChanged(addr & ~63ull, 64);
    } else {
      jit->ClearCache();
    }
  }

  void AddTicks(uint64_t n) override {
    left -= std::min(left, n);
  }

  uint64_t GetTicksRemaining() override {
    return std::min(left, MaxSlice);
  }

  uint64_t GetCNTPCT() override {
    return (uint64_t)((unsigned __int128)nowNs() * 24 / 1000);
  }
};

} // namespace

std::string dynarmicCommit() {
  return DYNARMIC_COMMIT;
}

bool dynarmicCanReserve() {
  void* p = reserveArena();

  if (p == MAP_FAILED) {
    return false;
  }

  munmap(p, ArenaSize);
  return true;
}

std::unique_ptr<Cpu> makeDynarmicCpu(CpuHandler* h) {
  return std::unique_ptr<Cpu>(new DynarmicCpu(h));
}
