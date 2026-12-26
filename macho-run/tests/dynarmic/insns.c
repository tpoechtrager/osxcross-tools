// Runs the functions of gen-insns.py with operands from a fixed seed. For macOS and for Linux on arm64, which says what
// a CPU does.
//   insns                  per function and FPCR: a hash of the results, one of the FPSR, and the name
//   insns NUMBER MODE      the operands and results of each case
#include <setjmp.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef __APPLE__
#include <sys/auxv.h>
#endif

struct insn {
  const char* name;
  void (*fn)(void);
  uint64_t feature;
};

extern struct insn insns[];

struct state {
  uint64_t q[16]; // q0-q7
  uint64_t x[8];
  uint64_t nzcv, fpcr, fpsr, pad;
  uint64_t mem[8];
} __attribute__((aligned(64)));

__attribute__((noinline)) static void run(struct state* s, void (*fn)(void)) {
  register struct state* p __asm__("x19") = s;
  register void (*f)(void) __asm__("x20") = fn;

  __asm__ volatile("ldp q0, q1, [x19]\n ldp q2, q3, [x19, #32]\n ldp q4, q5, [x19, #64]\n ldp q6, q7, [x19, #96]\n"
                   "ldp x0, x1, [x19, #128]\n ldp x2, x3, [x19, #144]\n ldp x4, x5, [x19, #160]\n ldp x6, x7, [x19, #176]\n"
                   "ldp x8, x9, [x19, #192]\n msr nzcv, x8\n msr fpsr, xzr\n msr fpcr, x9\n isb\n add x8, x19, #224\n mov x9, #0\n"
                   "clrex\n blr x20\n mrs x8, nzcv\n mrs x9, fpsr\n msr fpcr, xzr\n isb\n str x8, [x19, #192]\n str x9, [x19, #208]\n"
                   "stp q0, q1, [x19]\n stp q2, q3, [x19, #32]\n stp q4, q5, [x19, #64]\n stp q6, q7, [x19, #96]\n"
                   "stp x0, x1, [x19, #128]\n stp x2, x3, [x19, #144]\n stp x4, x5, [x19, #160]\n stp x6, x7, [x19, #176]\n"
                   : "+r"(p), "+r"(f)
                   :
                   : "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x30", "v0", "v1", "v2", "v3", "v4", "v5",
                     "v6", "v7", "v9", "cc", "memory");
}

static uint64_t seed;

static uint64_t rnd(void) { // splitmix64
  uint64_t z = seed += 0x9e3779b97f4a7c15ull;
  z = (z ^ z >> 30) * 0xbf58476d1ce4e5b9ull;
  z = (z ^ z >> 27) * 0x94d049bb133111ebull;
  return z ^ z >> 31;
}

// 64 bits that are interesting as one double, two floats, four halves or integers.
static uint64_t operand(void) {
  static const uint64_t d[] = {0, 0x3ff0000000000000, 0x7ff0000000000000, 0x7ff8000000000000, 0x7ff0000000000001, 0x7ffc0000deadbeef,
                               1, 0x000fffffffffffff, 0x0010000000000000, 0x7fefffffffffffff, 0x3fe0000000000000, 0x4004000000000000,
                               0x41dfffffffc00000, 0x43e0000000000000, 0x36a0000000000000, 0x3810000000000000, 0x47efffffe0000000,
                               0x3ff0000010000000, 0x3ff0000000000001};
  static const uint32_t s[] = {0, 0x3f800000, 0x7f800000, 0x7fc00000, 0x7f800001, 0x7fe0beef, 1, 0x007fffff, 0x00800000, 0x7f7fffff,
                               0x3f000000, 0x40200000, 0x4f000000, 0x4f7fffff, 0x5f000000, 0x33000000, 0x477fe000, 0x387fc000, 0x3f800001};
  static const uint16_t h[] = {0, 0x3c00, 0x7c00, 0x7e00, 0x7c01, 0x7d55, 1, 0x3ff, 0x400, 0x7bff, 0x3800, 0x4100, 0x7800, 0x3c01};
  uint64_t v = 0, sign = rnd();
  int i;

  switch (rnd() % 8) {
    case 0:
    case 1:
      return d[rnd() % (sizeof d / sizeof *d)] | (sign & 1ull << 63);
    case 2:
    case 3:
      for (i = 0; i < 2; i++) {
        v = v << 32 | s[rnd() % (sizeof s / sizeof *s)];
      }
      return v | (sign & 0x8000000080000000ull);
    case 4:
      for (i = 0; i < 4; i++) {
        v = v << 16 | h[rnd() % (sizeof h / sizeof *h)];
      }
      return v | (sign & 0x8000800080008000ull);
    case 5: // near 1: results that need rounding
      return rnd() % 2 ? (rnd() >> 12 | 0x3ff0000000000000ull) ^ (sign & 1ull << 63)
                       : ((rnd() & 0x007fffff007fffffull) | 0x3f8000003f800000ull) ^ (sign & 0x8000000080000000ull);
    case 6:
      return (uint64_t)((int64_t)(rnd() % 64) - 32);
    default:
      return rnd();
  }
}

static const struct {
  const char* name;
  uint32_t fpcr;
} modes[] = {{"nearest", 0}, {"up", 1u << 22}, {"down", 2u << 22}, {"zero", 3u << 22}, {"dn", 1u << 25}, {"fz", 1u << 24},
             {"fz-dn-up", 1u << 24 | 1u << 25 | 1u << 22}, {"fz16", 1u << 19}, {"ahp", 1u << 26}};
enum { MODES = sizeof modes / sizeof *modes };

static sigjmp_buf undefined;

static void onSigill(int sig) {
  siglongjmp(undefined, sig);
}

static void print(const char* what, const struct state* s) {
  int i;
  printf("%s\n", what);
  for (i = 0; i < 8; i++) {
    printf("  q%d %016llx %016llx  x%d %016llx  mem %016llx\n", i, (unsigned long long)s->q[2 * i + 1],
           (unsigned long long)s->q[2 * i], i, (unsigned long long)s->x[i], (unsigned long long)s->mem[i]);
  }
  printf("  nzcv %llx fpsr %llx\n", (unsigned long long)s->nzcv >> 28, (unsigned long long)s->fpsr);
}

static uint64_t hash(uint64_t h, const void* p, size_t n) {
  const uint64_t* w = p;
  for (; n; n -= 8) {
    h = (h ^ *w++) * 0x100000001b3ull;
    h ^= h >> 29;
  }
  return h;
}

static void test(int k, int mode, int verbose) {
  const int sequence = !strncmp(insns[k].name, "sequence", 8), cases = verbose || !sequence ? 64 : 24;
  uint64_t results = 0xcbf29ce484222325ull, flags = results;
  struct state s;
  int c, i;

  seed = (uint64_t)k << 32 | (uint64_t)mode;

  for (c = 0; c < cases; c++) {
    for (i = 0; i < 16; i++) {
      s.q[i] = operand();
    }
    for (i = 0; i < 8; i++) {
      s.x[i] = operand();
      s.mem[i] = operand();
    }
    if (c % 4 == 0) { // for cas
      s.x[0] = s.x[2] = s.x[1] = s.mem[0];
      s.x[3] = s.mem[1];
    }
    s.nzcv = rnd() & 0xf0000000;
    s.fpcr = modes[mode].fpcr;
    s.fpsr = s.pad = 0;

    if (verbose) {
      printf("case %d ", c);
      print("in", &s);
    }

    if (c == 0) { // a run without a look at the result: translating code can change the FPSR under dynarmic
      struct state first = s;
      run(&first, insns[k].fn);
    }

    run(&s, insns[k].fn);

    if (verbose) {
      print("out", &s);
    }

    results = hash(results, &s, offsetof(struct state, fpcr));
    results = hash(results, s.mem, sizeof s.mem);
    flags = hash(flags, &s.fpsr, 8);
  }

  printf("%d %s %016llx %016llx %s\n", k, modes[mode].name, (unsigned long long)results, (unsigned long long)flags, insns[k].name);
}

int main(int argc, char** argv) {
  uint64_t have = ~0ull;
  int k, m;
  struct sigaction sa;

#ifndef __APPLE__
  const unsigned long cap = getauxval(AT_HWCAP);
  static const int bits[] = {8, 12, 10, 20, 23, 21, 14, 13, 3}; // the features of gen-insns.py in HWCAP
  have = 0;
  for (k = 0; k < 9; k++) {
    have |= (uint64_t)(cap >> bits[k] & 1) << k;
  }
#endif
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = onSigill;
  sigaction(SIGILL, &sa, NULL);

  if (argc == 3) {
    test(atoi(argv[1]), atoi(argv[2]), 1);
    return 0;
  }

  for (k = 0; insns[k].fn; k++) {
    for (m = 0; m < MODES; m++) {
      if (insns[k].feature & ~have) {
        printf("%d %s - - %s\n", k, modes[m].name, insns[k].name);
      } else if (sigsetjmp(undefined, 1)) {
        printf("%d %s undefined - %s\n", k, modes[m].name, insns[k].name);
      } else {
        test(k, m, 0);
      }
    }
  }

  return 0;
}
