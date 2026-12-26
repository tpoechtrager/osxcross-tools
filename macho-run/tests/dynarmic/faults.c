// What a fault under dynarmic leaves behind: the address, the pc and the registers that the handler of the program sees,
// also after the block has run many times. A handler that repairs the page and returns runs the access again. Code that
// the program replaces is translated again. Exits with 0, or prints what is wrong. With an argument, it does not look at
// the condition flags: with real threads, dynarmic leaves out flags that the same block sets again.
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>

enum { Page = 16384 };

static struct {
  int count, sig, code;
  uint64_t addr, pc, x[4], flags;
} seen;
static char* repair; // the handler makes this page writable instead of skipping the instruction

static void onFault(int sig, siginfo_t* info, void* context) {
  ucontext_t* c = context;
  int i;

  seen.count++;
  seen.sig = sig;
  seen.code = info->si_code;
  seen.addr = (uint64_t)info->si_addr;
  seen.pc = c->uc_mcontext->__ss.__pc;
  seen.flags = c->uc_mcontext->__ss.__cpsr >> 28;

  for (i = 0; i < 4; i++) {
    seen.x[i] = c->uc_mcontext->__ss.__x[i];
  }

  if (repair) {
    mprotect(repair, Page, PROT_READ | PROT_WRITE);
  } else {
    c->uc_mcontext->__ss.__pc = c->uc_mcontext->__ss.__lr;
  }
}

static int failed, checkFlags;
#define EXPECT(what, a, b) expect(what, #a, (uint64_t)(a), (uint64_t)(b))

static void expect(const char* test, const char* what, uint64_t a, uint64_t b) {
  if (a != b && failed++ < 20) {
    printf("%s: %s is 0x%llx, not 0x%llx\n", test, what, (unsigned long long)a, (unsigned long long)b);
  }
}

// Each changes x3 and the flags before and after the access.
#define ACCESS(name, insn)                                                                                             \
  __asm__(".arch armv8.2-a\n.text\n.p2align 2\n_" #name ":\n add x3, x3, #1\n cmp x3, x3\n" insn                       \
          "\n add x3, x3, #1\n cmp x3, #0\n ret\n");                                                                   \
  extern void name(void*, uint64_t, uint64_t, uint64_t);
ACCESS(load, "ldr x2, [x0, #8]!")
ACCESS(loadPair, "ldp x1, x2, [x0], #16")
ACCESS(loadVectors, "ldp q1, q2, [x0, #-32]!")
ACCESS(store, "str x1, [x0], #8")
ACCESS(storePair, "stp x1, x2, [x0, #-16]!")
ACCESS(swap, "swpal x1, x2, [x0]")
ACCESS(compareSwap, "casal x1, x2, [x0]")
ACCESS(loadExclusive, "ldxr x2, [x0]\n stxr w2, x1, [x0]")
ACCESS(storeExclusive, "ldxr x2, [x0]\n stxr w2, x1, [x0]")
ACCESS(acquire, "ldar w2, [x0]")
ACCESS(release, "stlr w1, [x0]")

static const struct {
  const char* name;
  void (*fn)(void*, uint64_t, uint64_t, uint64_t);
  int write, offset, insn; // from x0; the number of the instruction in the function
} accesses[] = {{"ldr", load, 0, 8, 2},         {"ldp", loadPair, 0, 0, 2},   {"ldp q", loadVectors, 0, -32, 2},
                {"str", store, 1, 0, 2},        {"stp", storePair, 1, -16, 2}, {"swpal", swap, 1, 0, 2},
                {"casal", compareSwap, 1, 0, 2}, {"ldxr", loadExclusive, 0, 0, 2}, {"ldar", acquire, 0, 0, 2},
                {"stlr", release, 1, 0, 2},     {"stxr", storeExclusive, 2, 0, 3}};

static void check(int i, char* page, int sig, int code, int warm) {
  static char good[256] __attribute__((aligned(64)));
  const char* name = accesses[i].name;
  char* p = page - accesses[i].offset;

  while (warm--) {
    accesses[i].fn(good + 64, 1, 2, 3);
  }

  seen.count = 0;
  accesses[i].fn(p, 0x11, 0x22, 0x33);
  EXPECT(name, seen.count, 1);
  EXPECT(name, seen.sig, sig);
  EXPECT(name, seen.code, code);
  EXPECT(name, seen.addr, page);
  EXPECT(name, seen.pc, (uint64_t)accesses[i].fn + 4 * accesses[i].insn);
  EXPECT(name, seen.x[0], p);
  EXPECT(name, seen.x[1], 0x11);
  EXPECT(name, seen.x[3], 0x34);
  EXPECT(name, checkFlags ? seen.flags : 6, 6); // equal
}

static void code(uint32_t* p, int value) {
  p[0] = 0x52800000 | (uint32_t)value << 5; // mov w0, #value
  p[1] = 0xd65f03c0;                        // ret
}

int main(int argc, char** argv) {
  static const int signals[] = {SIGSEGV, SIGBUS, SIGILL};
  struct sigaction sa;
  char* m;
  volatile uint64_t* v;
  uint32_t* c;
  int i, warm;

  (void)argv;
  checkFlags = argc == 1;
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = onFault;
  sa.sa_flags = SA_SIGINFO;
  for (i = 0; i < 3; i++) {
    sigaction(signals[i], &sa, NULL);
  }

  m = mmap(NULL, 6 * Page, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
  mprotect(m + Page, Page, PROT_READ);
  mprotect(m + 3 * Page, Page, PROT_NONE);
  munmap(m + 5 * Page, Page);

  for (i = 0; i < (int)(sizeof accesses / sizeof *accesses); i++) {
    for (warm = 0; warm < 2000; warm += 1999) {
      if (accesses[i].write != 2) { // where the load of the pair does not fault before it
        check(i, m + 5 * Page, SIGSEGV, SEGV_MAPERR, warm);
        check(i, m + 3 * Page, SIGBUS, BUS_ADRERR, warm);
      }
      if (accesses[i].write) {
        check(i, m + Page, SIGBUS, BUS_ADRERR, warm);
      }
    }
  }

  // The second half of a pair is in the page that faults, and nothing was loaded or stored.
  seen.count = 0;
  loadPair(m + 3 * Page - 8, 1, 2, 3);
  EXPECT("ldp over the end", seen.addr, m + 3 * Page);
  EXPECT("ldp over the end", seen.x[1], 1);

  repair = m + Page;
  v = (uint64_t*)repair;
  for (i = 0; i < 100; i++) {
    seen.count = 0;
    v[1] += 1;
    mprotect(repair, Page, PROT_READ);
    v[1] += 2;
    mprotect(repair, Page, PROT_NONE);
    __atomic_fetch_add(&v[1], 3, __ATOMIC_SEQ_CST);
    mprotect(repair, Page, PROT_READ);
    EXPECT("repaired page", seen.count, 3);
  }
  EXPECT("repaired page", v[1], 600);
  repair = NULL;

  for (i = 0; i < 20; i++) { // mprotect, and a new mapping at the same address
    c = mmap(NULL, Page, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    code(c, i);
    mprotect(c, Page, PROT_READ | PROT_EXEC);
    EXPECT("code after mprotect", ((int (*)(void))c)(), i);
    mprotect(c, Page, PROT_READ | PROT_WRITE);
    code(c, 100 + i);
    mprotect(c, Page, PROT_READ | PROT_EXEC);
    EXPECT("code changed", ((int (*)(void))c)(), 100 + i);
    mprotect(c, Page, PROT_READ | PROT_WRITE);
    seen.count = 0;
    ((int (*)(void))c)();
    EXPECT("code not executable", seen.count, 1);
    EXPECT("code not executable", seen.addr, c);
    EXPECT("code not executable", seen.pc, c);
    munmap(c, Page);
  }

  c = mmap(NULL, Page, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_ANON | MAP_PRIVATE | MAP_JIT, -1, 0);
  for (i = 0; i < 20; i++) { // the program flushes the instruction cache itself
    code(c, i);
    __asm__ volatile("dc cvau, %0\n dsb ish\n ic ivau, %0\n dsb ish\n isb" : : "r"(c) : "memory");
    EXPECT("code after ic ivau", ((int (*)(void))c)(), i);
  }

  return failed != 0;
}
