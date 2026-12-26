/* The instructions that native-runner/patch-aarch64.c replaces, on every arm64 CPU: the code that replaces one must
 * leave the same registers, flags and memory as the emulation (tests/native-emulate/emulate.c checks that), and a
 * program that is interrupted anywhere in a stub must see the instruction either before or behind it.
 *
 * The code runs with all registers of a test, sp too. The breakpoints at its ends go to a signal handler, which has the
 * registers of the interrupted code and puts others into it. */
#define _GNU_SOURCE
#include "../../src/native-runner/patch-aarch64.h"
#include <pthread.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <ucontext.h>
#include <unistd.h>

#define PAGE 0x4000u
#define TEXT_SIZE (16u * PAGE)
#define AREA_SIZE (1u << 20)
#define BRK 0xd4200000u
#define NZCV 0xf0000000ull

static uint32_t* text;
static uint64_t area, stack; /* stack: the middle of the memory that sp and the base registers point to */
static int failures;
static const char* form = "";

static uint64_t rnd(void) { /* splitmix64 */
  static uint64_t state = 1;
  uint64_t z = state += 0x9e3779b97f4a7c15;

  z = (z ^ z >> 30) * 0xbf58476d1ce4e5b9;
  z = (z ^ z >> 27) * 0x94d049bb133111eb;
  return z ^ z >> 31;
}

/* The registers of the program: x0 ... x30, sp. */
struct regs {
  uint64_t x[32], pc, pstate;
};

static struct regs regs;     /* go in and come back */
static int stop_signal;      /* what has ended the run */
static uint64_t stop_fault;  /* si_addr */
static volatile int running; /* 1: the handler has to start the code, 2: it runs */
static int left;             /* patch_leave() of the interrupted code, if leave is set */
static int leave, leave_fault;
static uint64_t left_pc;

static void swap_registers(ucontext_t* uc, const struct regs* from, struct regs* to) {
  if (to) {
    memcpy(to->x, uc->uc_mcontext.regs, 31 * 8);
    to->x[31] = uc->uc_mcontext.sp;
    to->pc = uc->uc_mcontext.pc;
    to->pstate = uc->uc_mcontext.pstate;
  }
  if (from) {
    memcpy(uc->uc_mcontext.regs, from->x, 31 * 8);
    uc->uc_mcontext.sp = from->x[31];
    uc->uc_mcontext.pc = from->pc;
    uc->uc_mcontext.pstate = (uc->uc_mcontext.pstate & ~NZCV) | (from->pstate & NZCV);
  }
}

static struct regs saved;

static void on_signal(int sig, siginfo_t* info, void* context) {
  ucontext_t* uc = context;

  if (running == 1) {
    swap_registers(uc, &regs, &saved);
    saved.pc += 4;
    running = 2;
    return;
  }
  if (running != 2) {
    dprintf(2, "patch: %s: signal %d outside the tests, fault address %p, pc text %+lld, %08x\n", form, sig,
            info->si_addr, (long long)(uc->uc_mcontext.pc - (uint64_t)text), *(uint32_t*)uc->uc_mcontext.pc);
    _exit(3);
  }

  swap_registers(uc, 0, &regs);
  stop_signal = sig;
  stop_fault = (uint64_t)info->si_addr;
  if (leave) {
    left = patch_leave(regs.x, &regs.pc, &regs.pstate, leave_fault);
    left_pc = regs.pc;
  }
  swap_registers(uc, &saved, 0);
  running = 0;
}

/* Runs the program from regs on until the first signal. */
static void __attribute__((noinline)) run(void) {
  running = 1;
  __asm__ volatile("brk #1" ::: "memory");
}

static void writable(void) { /* patch_insn takes that away */
  mprotect(text, TEXT_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC);
}

static void store(uint32_t* at, uint32_t word) {
  *at = word;
  __builtin___clear_cache((char*)at, (char*)(at + 1));
}

static void set_up_text(void) {
  patch_lock();
  patch_add_text((uint64_t)text, TEXT_SIZE, area, AREA_SIZE);
  patch_unlock();
}

/* Both the area and the text are new again. */
static void renew(void) {
  patch_lock();
  patch_forget(area, AREA_SIZE, 1);
  munmap((void*)area, AREA_SIZE);
  patch_unlock();
  writable();
  for (unsigned i = 0; i < TEXT_SIZE / 4; i++)
    text[i] = BRK;
  __builtin___clear_cache((char*)text, (char*)text + TEXT_SIZE);
  set_up_text();
}

#define MEMORY 0x2000
static uint8_t before[MEMORY], after[MEMORY], ran[MEMORY];

static uint8_t* memory(void) {
  return (uint8_t*)stack - MEMORY / 2;
}

/* Below the red zone of the program, stubs may write. */
static int same_memory(uint64_t sp) {
  const uint8_t* now = memory();

  for (unsigned i = 0; i < MEMORY; i++) {
    const uint64_t address = (uint64_t)&now[i];

    if (now[i] != after[i] && !(address < sp - 128 && address >= sp - 160))
      return 0;
  }
  return 1;
}

static void bad(const char* what, uint32_t insn, const struct regs* want, const struct regs* got) {
  if (failures++ >= 20)
    return;
  printf("%s %08x: %s\n", form, insn, what);
  if (!want)
    return;
  for (int i = 0; i < 32; i++)
    if (want->x[i] != got->x[i])
      printf("  x%d: %016llx instead of %016llx\n", i, (unsigned long long)got->x[i], (unsigned long long)want->x[i]);
  if ((want->pstate ^ got->pstate) & NZCV)
    printf("  nzcv: %x instead of %x\n", (unsigned)(got->pstate >> 28 & 15), (unsigned)(want->pstate >> 28 & 15));
  if (want->pc != got->pc)
    printf("  pc: text %+lld instead of %+lld\n", (long long)(got->pc - (uint64_t)text),
           (long long)(want->pc - (uint64_t)text));
}

static int same(const struct regs* a, const struct regs* b) {
  return !memcmp(a->x, b->x, sizeof a->x) && a->pc == b->pc && !((a->pstate ^ b->pstate) & NZCV);
}

static uint64_t emulate(uint32_t insn, struct regs* r, enum mrun_result* result) {
  struct mrun_state s = {.x = r->x, .pstate = &r->pstate, .pc = &r->pc};

  *result = emulate_insn(insn, &s);
  if (*result == MRUN_DONE)
    r->pc += 4;
  return r->pc;
}

static uint64_t branch_to(uint32_t word, uint64_t pc) {
  return pc + (uint64_t)((int64_t)((uint64_t)word << 38) >> 36);
}

static unsigned next_site;

/* INSN with the registers START: through the code that replaces it, and with an interruption at each instruction of its
 * stub if EACH is set. */
static void check(uint32_t insn, const struct regs* start, int each) {
  struct regs first = *start, want;
  enum mrun_result result;
  uint32_t* at;

  if (next_site + 2 >= TEXT_SIZE / 4) {
    renew();
    next_site = 0;
  }

  at = &text[next_site];
  next_site += 2;
  first.pc = (uint64_t)at;
  want = first;

  /* The memory: random, and that of a cas has the expected value in half of the cases. */
  memcpy(memory(), before, MEMORY);
  emulate(insn, &want, &result);
  if (result != MRUN_DONE && result != MRUN_JUMP) {
    bad("not emulated", insn, 0, 0);
    return;
  }
  memcpy(after, memory(), MEMORY);

  writable();
  store(at, insn);
  patch_insn(insn, (uint64_t)at);
  if (*at == insn) {
    bad("not replaced", insn, 0, 0);
    return;
  }
  if (!patch_replaced(*at, (uint64_t)at))
    bad("the new word is not known", insn, 0, 0);

  memcpy(memory(), before, MEMORY);
  regs = first;
  leave = 0;
  run();
  memcpy(ran, memory(), MEMORY);
  if (stop_signal != SIGTRAP || !same(&want, &regs))
    bad(stop_signal != SIGTRAP ? "another signal" : "wrong registers", insn, &want, &regs);
  if (!same_memory(first.x[31]))
    bad("wrong memory", insn, 0, 0);

  if (!patch_has_stub(insn) || !each)
    return;

  struct patch_stub* s = (struct patch_stub*)(branch_to(*at, (uint64_t)at) - offsetof(struct patch_stub, code));
  uint32_t original;
  uint64_t site;

  if (!patch_original((uint64_t)s, &original, &site) || original != insn || site != (uint64_t)at)
    bad("patch_original", insn, 0, 0);

  /* A CPU that has the instruction goes on behind it. */
  if (s->insn != insn || branch_to(s->next, (uint64_t)&s->next) != (uint64_t)(at + 1))
    bad("the first words", insn, 0, 0);

  int stored = 0; /* the interruption was behind the store */

  for (int k = -1; k <= s->branch; k++) {
    uint32_t* word = k < 0 ? &s->insn : &s->code[k];
    const uint32_t replaced = *word;
    const int is_cbnz = replaced >> 24 == 0x35 && k == s->commit;

    memcpy(memory(), before, MEMORY);
    store(word, BRK);
    regs = first;
    if (k < 0)
      regs.pc = (uint64_t)word;
    leave = 1;
    leave_fault = 0;
    run();
    leave = 0;
    store(word, replaced);

    /* cas jumps over one instruction if the values are the same. */
    if (left == PATCH_OUTSIDE && k > 0 && s->code[k - 1] >> 24 == 0x34 + 0x80 * (insn >> 30 == 3) && same(&want, &regs))
      continue;

    const int behind = left == PATCH_BEHIND, first_store = behind && !stored;

    if (stop_signal != SIGTRAP || left == PATCH_OUTSIDE) {
      bad("not interrupted in the stub", insn, 0, 0);
      return;
    }
    if (stored && !behind)
      bad("back over the store", insn, 0, 0);
    stored |= behind;
    if (first_store && is_cbnz != (a64_decode(insn) != A64_LDAPUR))
      bad("the store is at another place", insn, 0, 0);
    if (!same(behind ? &want : &first, &regs)) {
      char text_of[64];

      snprintf(text_of, sizeof text_of, "interrupted at %d, %s", k, behind ? "behind" : "before");
      bad(text_of, insn, behind ? &want : &first, &regs);
    }

    if (behind ? !same_memory(first.x[31]) : 0)
      bad("wrong memory behind an interruption", insn, 0, 0);
    if (!behind) { /* the instruction starts again and must do its work once */
      regs = first;
      run();
      if (!same(&want, &regs) || !same_memory(first.x[31]))
        bad("wrong after an interruption", insn, &want, &regs);
    }

    /* The store has failed: the loop starts again. */
    if (is_cbnz) {
      uint32_t* stlxr = word - 1;
      const uint32_t old = *stlxr;

      memcpy(memory(), before, MEMORY);
      store(word, BRK);
      store(stlxr, 0x52800020 | (old >> 16 & 31)); /* mov w, #1 */
      regs = first;
      leave = 1;
      run();
      leave = 0;
      store(word, replaced);
      store(stlxr, old);
      if (left != PATCH_BEFORE || !same(&first, &regs))
        bad("a failed store", insn, &first, &regs);
    }
  }

  if (!stored)
    bad("never behind", insn, 0, 0);
}

/* The base register points to memory that is not mapped or not aligned: the emulation must get the registers that the
 * instruction had. */
static void check_fault(uint32_t insn, const struct regs* start, int want_signal) {
  struct regs first = *start;
  uint32_t* at = &text[next_site];
  uint32_t original;
  uint64_t site;

  next_site += 2;
  first.pc = (uint64_t)at;
  writable();
  store(at, insn);
  patch_insn(insn, (uint64_t)at);
  regs = first;
  leave = leave_fault = 1;
  run();
  leave = leave_fault = 0;
  if (stop_signal != want_signal || left != PATCH_BEFORE || !patch_original(left_pc, &original, &site) ||
      original != insn || site != (uint64_t)at) {
    bad("a fault", insn, 0, 0);
    printf("  signal %d, fault address %llx\n", stop_signal, (unsigned long long)stop_fault);
    return;
  }
  regs.pc = site;
  if (!same(&first, &regs))
    bad("a fault", insn, &first, &regs);
}

static uint64_t value(void) {
  static const uint64_t some[] = {0, 1, ~0ull, 0x7f, 0x80, 0xff, 0x7fff, 0x8000, 0xffff, 0x7fffffff, 0x80000000,
                                  0xffffffff, 0x7fffffffffffffff, 0x8000000000000000};
  const uint64_t r = rnd();

  return r & 1 ? some[(r >> 8) % (sizeof some / sizeof some[0])] ^ (r >> 1 & 7 ? 0 : r << 32) : r;
}

static void fill(struct regs* r) {
  for (int i = 0; i < 31; i++)
    r->x[i] = value();
  r->x[31] = stack - 512;
  r->pstate = rnd() & NZCV;
  for (int i = 0; i < MEMORY / 8; i++) {
    const uint64_t v = value();

    memcpy(before + i * 8, &v, 8);
  }
}

static const unsigned REGS[] = {0, 1, 8, 9, 10, 11, 12, 13, 14, 16, 17, 18, 29, 30, 31};
#define NREGS (sizeof REGS / sizeof REGS[0])

static unsigned any(void) {
  return REGS[rnd() % NREGS];
}

static void set_base(struct regs* r, uint32_t insn, int64_t offset) {
  const unsigned rn = RN(insn);

  /* In the red zone too. */
  if (rn != 31)
    r->x[rn] = stack - 512 - 128 + rnd() % 64 * 16 - (uint64_t)offset;
}

static void test_lse(int rounds) {
  for (int round = 0; round < rounds; round++)
    for (unsigned size = 0; size < 4; size++)
      for (unsigned op = 0; op < 10; op++)
        for (unsigned order = 0; order < 4; order++) {
          const unsigned rs = any(), rt = any(), rn = any();
          uint32_t insn;
          struct regs r;

          fill(&r);
          if (op == 9) { /* cas: A is bit 22, R bit 15 */
            insn = size << 30 | 0x08a07c00 | (order & 1) << 22 | (order >> 1) << 15 | rs << 16 | rn << 5 | rt;
            form = "cas";
          } else {
            insn = size << 30 | 0x38200000 | order << 22 | op << 12 | rs << 16 | rn << 5 | rt;
            form = op == 8 ? "swp" : "ldadd, ...";
          }
          set_base(&r, insn, 0);

          if (rnd() & 1) { /* the operand is the value in memory, with other bits above */
            uint64_t v;

            memcpy(&v, before + (r.x[rn] - (uint64_t)memory()), 8);
            if (rs != 31 && rs != rn)
              r.x[rs] = size == 3 ? v : (v & ((1ull << (8 << size)) - 1)) | rnd() << (8 << size);
          }
          check(insn, &r, 1);
        }
}

static void test_rcpc2(int rounds) {
  form = "ldapur, stlur";
  for (int round = 0; round < rounds; round++)
    for (unsigned size = 0; size < 4; size++)
      for (unsigned opc = 0; opc < (size == 3 ? 2u : size == 2 ? 3u : 4u); opc++) {
        const int offset = (int)(rnd() % 512) - 256;
        const uint32_t insn = size << 30 | 0x19000000 | opc << 22 | ((uint32_t)offset & 511) << 12 | any() << 5 | any();
        struct regs r;

        fill(&r);
        /* With sp as the base: not aligned, which the emulation refuses. */
        if (RN(insn) == 31 && offset & ((1 << size) - 1))
          continue;
        set_base(&r, insn, offset);
        check(insn, &r, 1);
      }
}

static void test_direct(int rounds) {
  for (int round = 0; round < rounds; round++) {
    struct regs r;

    for (unsigned size = 0; size < 4; size++) {
      uint32_t insn = size << 30 | 0x38a0c000 | (round & 1 ? 31 : (uint32_t)rnd() & 31) << 16 | any() << 5 | any();

      form = "ldapr";
      fill(&r);
      set_base(&r, insn, 0);
      check(insn, &r, 0);
      for (int load = 0; load < 2; load++) {
        insn = size << 30 | (load ? 0x08df7c00 : 0x089f7c00) | any() << 5 | any();
        form = "ldlar, stllr";
        fill(&r);
        set_base(&r, insn, 0);
        check(insn, &r, 0);
      }
    }

    for (int dpb2 = 0; dpb2 < 2; dpb2++) {
      const unsigned rt = REGS[rnd() % (NREGS - 1)];

      form = "dc cvap";
      fill(&r);
      r.x[rt] = stack + 5;
      check((dpb2 ? 0xd50b7d20 : 0xd50b7c20) | rt, &r, 0);
    }

    /* The target is a breakpoint: the first word of the page behind. */
    static const uint32_t branches[] = {0xd65f0bff, 0xd65f0fff, 0xd61f081f, 0xd61f0c1f, 0xd63f081f,
                                        0xd63f0c1f, 0xd71f0800, 0xd71f0c00, 0xd73f0800, 0xd73f0c00};

    form = "braa, ...";
    for (unsigned i = 0; i < sizeof branches / sizeof branches[0]; i++) {
      uint32_t insn = branches[i];
      const unsigned rn = i < 2 ? 30 : REGS[rnd() % (NREGS - 1)];

      insn |= rn << 5;
      if (i < 2)
        insn = branches[i];
      if (i >= 6)
        insn |= any();
      fill(&r);
      r.x[rn] = (uint64_t)&text[TEXT_SIZE / 4 - 1 - rnd() % 2];
      check(insn, &r, 0);
    }

    form = "ldraa, ldrab";
    for (unsigned i = 0; i < 4; i++) {
      int offset = (int)(rnd() % 1024) - 512; /* times 8 */
      unsigned rn = any(), rt = any();

      if (i & 1)
        offset = (int)(rnd() % 64) - 32;
      else if (offset < -32)
        offset += 512;
      if (i & 1 && rn == rt)
        rt = rn == 0 ? 1 : 0;
      const uint32_t insn = 0xf8200400 | (i >> 1) << 23 | ((uint32_t)offset >> 9 & 1) << 22 |
                            ((uint32_t)offset & 511) << 12 | (i & 1) << 11 | rn << 5 | rt;

      fill(&r);
      if (rn == 31 && offset > 100)
        continue;
      set_base(&r, insn, offset * 8);
      check(insn, &r, 0);
    }

    form = "pac, aut, xpac";
    for (unsigned op = 0; op < 8; op++) {
      const uint32_t insn = 0xdac10000 | op << 10 | any() << 5 | any();
      const uint32_t zero = 0xdac123e0 | op << 10 | any();

      fill(&r);
      check(insn, &r, 0);
      check(zero, &r, 0);
    }
    check(0xdac143e0 | any(), &r, 0);
    check(0xdac147e0 | any(), &r, 0);
    form = "pacga";
    check(0x9ac03000 | any() << 16 | any() << 5 | any(), &r, 0);
  }

  /* Those with writeback and an offset that no ldr has, or with the same register twice, stay. */
  form = "ldraa";
  if (patch_direct(0xf8220c00 | 1 << 5) || patch_direct(0xf8620400 | 1 << 5) || patch_direct(0xf8200c21))
    bad("replaced, but it has no ldr", 0, 0, 0);
}

static void test_faults(void) {
  struct regs r;
  void* hole = mmap(0, PAGE * 2, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  void* read_only = mmap(0, PAGE, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  static const uint32_t insns[] = {0xf8200000, 0x38206000, 0x78e04000, 0xb8208000, 0xc8a07c00, 0x48e0fc00,
                                   0xd9000000, 0x19000000, 0x99400000, 0xd9400000};

  renew();
  next_site = 0;
  form = "fault";
  for (unsigned i = 0; i < sizeof insns / sizeof insns[0]; i++)
    for (int round = 0; round < 50; round++) {
      const int lse = i < 6, load = i > 7;
      unsigned rn = any();
      uint32_t insn = insns[i] | rn << 5 | any() | (lse ? any() << 16 : 0);

      if (rn != 31) {
        fill(&r);
        r.x[rn] = (uint64_t)hole + 64;
        check_fault(insn, &r, SIGSEGV);
        r.x[rn] = 0;
        check_fault(insn, &r, SIGSEGV);
        r.x[rn] = (uint64_t)read_only + 64;
        if (!load)
          check_fault(insn, &r, SIGSEGV);
        r.x[rn] = stack + 15; /* across 16 bytes, which LSE2 does not allow either */
        if (lse && insn >> 30)
          check_fault(insn, &r, SIGBUS);
      } else {
        rn = 0;
        insn &= ~(31u << 5);
      }

      if (lse) { /* no room for the stub, and sp not aligned */
        fill(&r);
        r.x[31] = (uint64_t)hole + PAGE * 2;
        r.x[rn] = stack;
        check_fault(insn, &r, SIGSEGV);
        r.x[31] = stack + 8;
        check_fault(insn, &r, SIGBUS);
      }
    }
  munmap(hole, PAGE * 2);
  munmap(read_only, PAGE);
}

/* Timer signals at any point: threads add to the same words through stubs with different registers and use the flags
 * and the scratch registers. */
#define THREADS 6
static _Alignas(128) uint64_t sums[8];
static uint64_t rounds_of_storm;
static uint64_t interrupted_in_stub;
static uint32_t* storm_code;

static void on_timer(int sig, siginfo_t* info, void* context) {
  ucontext_t* uc = context;
  struct regs r;
  uint64_t before_pc;

  (void)sig, (void)info;
  swap_registers(uc, 0, &r);
  before_pc = r.pc;
  if (patch_leave(r.x, &r.pc, &r.pstate, 0) != PATCH_OUTSIDE) {
    __atomic_add_fetch(&interrupted_in_stub, 1, __ATOMIC_RELAXED);
    if (before_pc == r.pc)
      _exit(4);
    swap_registers(uc, &r, 0);
  }
}

static void* storm(void* arg) {
  uint64_t bad_rounds;

  /* x0: sums, x1: rounds, returns the number of rounds with a wrong register. */
  register uint64_t x0 __asm__("x0") = (uint64_t)sums;
  register uint64_t x1 __asm__("x1") = rounds_of_storm;
  register uint32_t* x16 __asm__("x16") = storm_code;

  (void)arg;
  __asm__ volatile("blr x16"
                   : "+r"(x0), "+r"(x1), "+r"(x16)
                   :
                   : "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x17",
                     "x30", "cc", "memory");
  bad_rounds = x0;
  return (void*)bad_rounds;
}

/* Written with .inst, because the assembler needs no more than ARMv8.0 for the rest of the file. */
__asm__(
    ".text\n"
    ".balign 4\n"
    "storm_template:\n"
    "  mov   x2, #0\n"
    "  mov   x9, #1\n"
    "  mov   x10, #0x1010\n"
    "  mov   x11, #0x1111\n"
    "  mov   x12, #0x1212\n"
    "  mov   x13, #0x1313\n"
    "  mov   x14, #0x1414\n"
    "1:\n"
    "  cmp   x1, x1\n"
    "  .inst 0xf8290003\n" /* ldadd x9, x3, [x0] */
    "  b.ne  2f\n"
    "  add   x4, x0, #8\n"
    "  .inst 0xf8e9009f\n" /* ldaddal x9, xzr, [x4] */
    "  add   x5, x0, #16\n"
    "  .inst 0x786900a6\n" /* ldaddlh w9, w6, [x5] */
    "  add   x5, x0, #24\n"
    "  mvn   x7, xzr\n"
    "  .inst 0xf82740a6\n" /* ldsmax x7, x6, [x5]: 0 stays */
    "  cbnz  x6, 2f\n"
    "  .inst 0x382770a6\n" /* ldumin w7, w6, [x5], byte */
    "  cbnz  x6, 2f\n"
    "  b.ne  2f\n"
    "  add   x5, x0, #32\n"
    "  ldr   x6, [x5]\n"
    "3:\n"
    "  mov   x7, x6\n"
    "  add   x8, x6, #1\n"
    "  .inst 0xc8e6fca8\n" /* casal x6, x8, [x5] */
    "  cmp   x6, x7\n"
    "  b.ne  3b\n"
    "  sub   sp, sp, #16\n"
    "  mov   x8, #5\n"
    "  str   x8, [sp]\n"
    "  .inst 0xf82903ea\n" /* ldadd x9, x10, [sp] */
    "  ldr   x8, [sp], #16\n"
    "  cmp   x8, #6\n"
    "  ccmp  x10, #5, #0, eq\n"
    "  mov   x10, #0x1010\n"
    "  mov   x8, #0x1111\n"
    "  ccmp  x11, x8, #0, eq\n"
    "  mov   x8, #0x1212\n"
    "  ccmp  x12, x8, #0, eq\n"
    "  mov   x8, #0x1313\n"
    "  ccmp  x13, x8, #0, eq\n"
    "  mov   x8, #0x1414\n"
    "  ccmp  x14, x8, #0, eq\n"
    "  ccmp  x9, #1, #0, eq\n"
    "  b.eq  4f\n"
    "2:\n"
    "  add   x2, x2, #1\n"
    "4:\n"
    "  subs  x1, x1, #1\n"
    "  b.ne  1b\n"
    "  mov   x0, x2\n"
    "  ret\n"
    "storm_end:\n");
extern const uint32_t storm_template[], storm_end[];

static void test_storm(uint64_t rounds) {
  pthread_t t[THREADS];
  void* wrong;
  struct sigaction sa = {.sa_sigaction = on_timer, .sa_flags = SA_SIGINFO | SA_RESTART};
  struct itimerval timer = {{0, 50}, {0, 50}};
  const struct itimerval off = {{0, 0}, {0, 0}};
  const uint64_t n = (uint64_t)(storm_end - storm_template);

  renew();
  form = "storm";
  storm_code = text;
  for (uint64_t i = 0; i < n; i++)
    store(&text[i], storm_template[i]);
  for (uint64_t i = 0; i < n; i++)
    patch_insn(text[i], (uint64_t)&text[i]);

  rounds_of_storm = rounds;
  sigaction(SIGALRM, &sa, 0);
  setitimer(ITIMER_REAL, &timer, 0);
  for (int i = 0; i < THREADS; i++)
    if (pthread_create(&t[i], 0, storm, 0)) {
      perror("pthread_create");
      exit(1);
    }

  /* SIGALRM goes to any thread, so each gets more of them here. */
  for (int k = 0; k < 4000; k++) {
    pthread_kill(t[k % THREADS], SIGALRM);
    usleep(20);
  }
  for (int i = 0; i < THREADS; i++) {
    pthread_join(t[i], &wrong);
    if (wrong)
      bad("wrong registers after a signal", 0, 0, 0);
  }
  setitimer(ITIMER_REAL, &off, 0);
  if (sums[0] != rounds * THREADS || sums[1] != rounds * THREADS || (sums[2] & 0xffff) != (rounds * THREADS & 0xffff) ||
      sums[3] || sums[4] != rounds * THREADS)
    bad("wrong sums", 0, 0, 0);
  printf("storm: %llu signals in a stub\n", (unsigned long long)interrupted_in_stub);
  if (!interrupted_in_stub)
    bad("no signal has hit a stub", 0, 0, 0);
}

/* What patch_forget() does to the ranges, and a full area. */
static void test_ranges(void) {
  const uint32_t ldadd = 0xf8200000, ldapr = 0xf8bfc000;
  uint32_t* const page2 = text + 2 * PAGE / 4;

  form = "ranges";
  renew();
  text[0] = page2[0] = page2[1] = page2[PAGE / 4] = ldadd;
  patch_lock();
  patch_forget((uint64_t)page2, PAGE, 0); /* in the middle, only the protection */
  patch_unlock();
  patch_insn(ldadd, (uint64_t)text);
  patch_insn(ldadd, (uint64_t)page2);
  patch_insn(ldadd, (uint64_t)&page2[PAGE / 4]);
  if (text[0] == ldadd || page2[PAGE / 4] == ldadd)
    bad("not replaced around a change of the protection", ldadd, 0, 0);
  if (page2[0] != ldadd)
    bad("replaced in a page whose protection has changed", ldadd, 0, 0);
  if (!patch_replaced(0xc8dffc00, (uint64_t)page2)) /* ldar */
    bad("a word that was replaced before the change is not known", 0, 0, 0);

  /* Another word than the one that was emulated. */
  writable();
  page2[PAGE / 4 + 1] = 0xd503201f;
  patch_insn(ldadd, (uint64_t)&page2[PAGE / 4 + 1]);
  if (page2[PAGE / 4 + 1] != 0xd503201f)
    bad("a word was replaced that has changed", ldadd, 0, 0);
  if (patch_replaced(0, (uint64_t)text) || patch_replaced(0x14000001, (uint64_t)text) ||
      patch_replaced(0xc8dffc00, (uint64_t)text - 4) || patch_replaced(0xc8dffc00, (uint64_t)text + TEXT_SIZE))
    bad("patch_replaced knows too much", 0, 0, 0);

  /* Many pieces: more than there are records. */
  const uint64_t page = (uint64_t)sysconf(_SC_PAGESIZE), pieces = 5000;
  char* big = mmap(0, 2 * pieces * page, PROT_READ | PROT_WRITE | PROT_EXEC,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  uint32_t *first = (uint32_t*)(big + page), *last = (uint32_t*)(big + (2 * pieces - 1) * page);

  *first = *last = ldapr;
  patch_lock();
  patch_add_text((uint64_t)big, 2 * pieces * page, area, AREA_SIZE);
  for (uint64_t i = 0; i < pieces; i++)
    patch_forget((uint64_t)big + 2 * i * page, page, 0);
  patch_unlock();
  patch_insn(ldapr, (uint64_t)first);
  patch_insn(ldapr, (uint64_t)last);
  if (*first == ldapr)
    bad("not replaced in a small piece", ldapr, 0, 0);
  if (*last != ldapr)
    bad("replaced without a record", ldapr, 0, 0);
  munmap(big, 2 * pieces * page);

  /* A full area: the rest stays. */
  renew();
  unsigned stubs = 0;
  const uint64_t none = patch_counters->events[PATCH_NO_STUB];

  writable();
  for (unsigned i = 0; i < TEXT_SIZE / 4; i++)
    text[i] = ldadd;
  for (unsigned i = 0; i < TEXT_SIZE / 4; i++)
    patch_insn(ldadd, (uint64_t)&text[i]);
  for (unsigned i = 0; i < TEXT_SIZE / 4; i++)
    stubs += text[i] != ldadd;
  if (stubs != AREA_SIZE / sizeof(struct patch_stub) ||
      patch_counters->events[PATCH_NO_STUB] - none != TEXT_SIZE / 4 - stubs)
    bad("the number of stubs", ldadd, 0, 0);

  /* An area at an address that is in use, and one out of reach. */
  patch_lock();
  patch_forget(area, AREA_SIZE, 1);
  munmap((void*)area, AREA_SIZE);
  patch_add_text((uint64_t)text, TEXT_SIZE, stack & ~(uint64_t)(PAGE - 1), PAGE);
  patch_unlock();
  writable();
  text[0] = ldadd;
  patch_insn(ldadd, (uint64_t)text);
  if (text[0] != ldadd)
    bad("replaced without an area", ldadd, 0, 0);
  set_up_text();
}

int main(int argc, char** argv) {
  const int rounds = argc > 1 ? atoi(argv[1]) : 30;
  static uint8_t signal_stack[0x20000];
  const stack_t alternate = {.ss_sp = signal_stack, .ss_size = sizeof signal_stack};
  struct sigaction sa = {.sa_sigaction = on_signal, .sa_flags = SA_SIGINFO | SA_ONSTACK};
  static const int signals[] = {SIGTRAP, SIGSEGV, SIGBUS, SIGILL};
  char* p = mmap(0, TEXT_SIZE + AREA_SIZE + PAGE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1,
                 0);
  char* m = mmap(0, 8 * PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

  if (p == MAP_FAILED || m == MAP_FAILED) {
    perror("mmap");
    return 1;
  }

  p = (char*)(((uint64_t)p + PAGE - 1) & ~(uint64_t)(PAGE - 1));
  text = (uint32_t*)p;
  area = (uint64_t)p + TEXT_SIZE;
  stack = (uint64_t)m + 4 * PAGE;
  sigaltstack(&alternate, 0);
  for (unsigned i = 0; i < sizeof signals / sizeof signals[0]; i++)
    sigaction(signals[i], &sa, 0);

  renew();
  test_direct(rounds);
  test_rcpc2(rounds);
  test_lse(rounds);
  test_faults();
  test_ranges();
  test_storm(argc > 2 ? strtoull(argv[2], 0, 0) : 100000);
  if (failures)
    printf("%d failures\n", failures);
  return failures != 0;
}
