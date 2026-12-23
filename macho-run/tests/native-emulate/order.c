/* The memory order of the emulated atomics, on every arm64 CPU: two threads on two CPUs, each changes a word of its own
 * with swpal, casal or caspal and then reads the word of the other one with ldr. At least one of them must see the
 * change of the other. Without a barrier behind the emulated instruction, a CPU can execute the ldr first. */
#define _GNU_SOURCE
#include "../../src/native-runner/emulate-aarch64.h"
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>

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
static int cpus[2], rounds, failed;
static _Alignas(128) int arrived;

/* Both threads leave it at the same time. */
static void meet(int step) {
  __atomic_add_fetch(&arrived, 1, __ATOMIC_SEQ_CST);
  while (__atomic_load_n(&arrived, __ATOMIC_ACQUIRE) < 2 * step)
    ;
}

static void* run(void* arg) {
  const int me = (int)(long)arg;
  uint64_t x[32] = {0};
  struct emu_state s = {.x = x};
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
      if (emulate_insn(insn, &s) != EMU_DONE)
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

  for (unsigned k = 0; k < sizeof insns / sizeof insns[0]; k++)
    for (int pair = 0; pair < count * count; pair++) {
      pthread_t t[2];

      if (pair / count >= pair % count)
        continue;
      cpus[0] = usable[pair / count * n / count];
      cpus[1] = usable[pair % count * n / count];
      insn = insns[k].insn;
      failed = arrived = 0;

      for (long i = 0; i < 2; i++)
        if (pthread_create(&t[i], 0, run, (void*)i)) {
          perror("pthread_create");
          return 1;
        }
      for (int i = 0; i < 2; i++)
        pthread_join(t[i], 0);

      if (failed) {
        printf("%s, CPUs %d and %d: %d of %d times, no thread saw the change of the other\n", insns[k].name, cpus[0],
               cpus[1], failed, rounds * WORDS);
        bad = 1;
      }
    }

  return bad;
}
