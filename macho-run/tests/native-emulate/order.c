/* The memory order of the emulated atomics, on every arm64 CPU: two threads on two CPUs, each changes a word of its own
 * with swpal, casal or caspal and then reads the word of the other one with ldr. At least one of them must see the
 * change of the other. Without a barrier behind the emulated instruction, a CPU can execute the ldr first. The same for
 * the code of patch-aarch64.c that replaces swpal and casal. */
#define _GNU_SOURCE
#include "../../src/native-runner/patch-aarch64.h"
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>

#define WORDS 1000

static struct {
  _Alignas(128) uint64_t word[2]; /* caspal changes both */
} words[2][WORDS];
static uint64_t seen[2][WORDS];

static const struct {
  const char* name;
  uint32_t insn;
} insns[] = {
    {"swpal", 0xf8e08041},  /* swpal x0, x1, [x2] */
    {"casal", 0xc8e4fc40},  /* casal x4, x0, [x2] */
    {"caspal", 0x4864fc40}, /* caspal x4, x5, x0, x1, [x2] */
};

static uint32_t insn;
static uint32_t* code; /* a function that executes insn, and ldr x3, [x6] behind it */
static int replaced;   /* use it */
static int cpus[2], rounds, failed;
static _Alignas(128) int arrived;

static uint64_t run_code(uint64_t* x, uint64_t* other) {
  register uint64_t x0 __asm__("x0") = x[0];
  register uint64_t x1 __asm__("x1") = x[1];
  register uint64_t x2 __asm__("x2") = x[2];
  register uint64_t x3 __asm__("x3");
  register uint64_t x4 __asm__("x4") = x[4];
  register uint64_t* x6 __asm__("x6") = other;
  register uint32_t* x7 __asm__("x7") = code;

  __asm__ volatile("blr x7" : "+r"(x0), "+r"(x1), "=r"(x3), "+r"(x4) : "r"(x2), "r"(x6), "r"(x7) : "x30", "memory");
  return x3;
}

/* Returns 0 for caspal, which is not replaced. */
static int replace(void) {
  const uint64_t size = 0x10000, page = 0x4000;
  char* p = code ? (char*)code : mmap(0, 2 * size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

  if (p == MAP_FAILED || mmap(p, page, PROT_READ | PROT_WRITE | PROT_EXEC,
                              MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED) {
    perror("mmap");
    exit(1);
  }

  code = (uint32_t*)p;
  code[0] = insn;
  code[1] = 0xf94000c3; /* ldr x3, [x6] */
  code[2] = 0xd65f03c0; /* ret */
  __builtin___clear_cache(p, p + 12);
  patch_lock();
  patch_forget((uint64_t)p + size, size, 1);
  munmap(p + size, size);
  patch_add_text((uint64_t)p, page, (uint64_t)p + size, size);
  patch_unlock();
  patch_insn(insn, (uint64_t)p);
  return code[0] != insn;
}

/* Both threads leave it at the same time. */
static void meet(int step) {
  __atomic_add_fetch(&arrived, 1, __ATOMIC_SEQ_CST);
  while (__atomic_load_n(&arrived, __ATOMIC_ACQUIRE) < 2 * step)
    ;
}

static void* run(void* arg) {
  const int me = (int)(long)arg;
  uint64_t x[32] = {0};
  struct mrun_state s = {.x = x};
  cpu_set_t set;

  CPU_ZERO(&set);
  CPU_SET(cpus[me], &set);
  if (sched_setaffinity(0, sizeof set, &set)) {
    perror("sched_setaffinity");
    exit(1);
  }

  for (int round = 0, step = 0; round < rounds; round++) {
    for (int i = 0; i < WORDS; i++)
      words[me][i].word[0] = words[me][i].word[1] = 0;

    meet(++step);
    for (int i = 0; i < WORDS; i++) {
      x[0] = x[1] = 1;
      x[4] = x[5] = 0;
      x[2] = (uint64_t)&words[me][i];
      if (replaced) {
        seen[me][i] = run_code(x, &words[!me][i].word[0]);
        continue;
      }
      if (emulate_insn(insn, &s) != MRUN_DONE)
        exit(1);
      __asm__ volatile("ldr %0, %1" : "=r"(seen[me][i]) : "m"(words[!me][i].word[0]));
    }
    meet(++step);

    if (me == 0)
      for (int i = 0; i < WORDS; i++)
        failed += !seen[0][i] && !seen[1][i];
    meet(++step);
  }

  return 0;
}

int main(int argc, char** argv) {
  int usable[CPU_SETSIZE], n = 0, bad = 0;
  cpu_set_t set;

  rounds = argc > 1 ? atoi(argv[1]) : 300;
  if (sched_getaffinity(0, sizeof set, &set)) {
    perror("sched_getaffinity");
    return 1;
  }
  for (int i = 0; i < CPU_SETSIZE; i++)
    if (CPU_ISSET(i, &set))
      usable[n++] = i;
  if (n < 2) {
    printf("skipped, one CPU\n");
    return 0;
  }

  /* Every pair of at most 8 CPUs, spread over all: which pairs show an error depends on the kinds of the cores. */
  const int count = n < 8 ? n : 8;

  for (unsigned k = 0; k < 2 * sizeof insns / sizeof insns[0]; k++) {
    insn = insns[k / 2].insn;
    replaced = k & 1;
    if (replaced && !replace()) {
      if (a64_decode(insn) != A64_CASP) {
        printf("%s: not replaced\n", insns[k / 2].name);
        bad = 1;
      }
      continue;
    }

    for (int pair = 0; pair < count * count; pair++) {
      pthread_t t[2];

      if (pair / count >= pair % count)
        continue;
      cpus[0] = usable[pair / count * n / count];
      cpus[1] = usable[pair % count * n / count];
      failed = arrived = 0;

      for (long i = 0; i < 2; i++)
        if (pthread_create(&t[i], 0, run, (void*)i)) {
          perror("pthread_create");
          return 1;
        }
      for (int i = 0; i < 2; i++)
        pthread_join(t[i], 0);

      if (failed) {
        printf("%s%s, CPUs %d and %d: %d of %d times, no thread saw the change of the other\n", insns[k / 2].name,
               replaced ? " (replaced)" : "", cpus[0], cpus[1], failed, rounds * WORDS);
        bad = 1;
      }
    }
  }

  return bad;
}
