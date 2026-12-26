// The order and atomicity of memory accesses between threads that run at the same time. Every test does something that
// an arm64 CPU must not let another thread see in another order, or in two parts, and counts the violations. "relaxed"
// results may happen: the one of plain store buffering shows that the threads do overlap closely enough for the test.
// Usage: litmus [milliseconds per test]. Exits with 1 after a violation.
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define ASM(text, ...) __asm__ volatile(".arch armv8.4-a\n" text : __VA_ARGS__)

enum { Batch = 512, Stride = 16 }; // locations per round, and words between them (128 bytes)

static uint64_t limit = 200;
static uint64_t x[Batch * Stride] __attribute__((aligned(128))), y[Batch * Stride] __attribute__((aligned(128)));
static uint64_t r[4][Batch];
static int failures;

static uint64_t now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}

// ---- Tests with one access or two in each thread, on many locations at once ----

typedef void (*Body)(uint64_t* x, uint64_t* y, uint64_t* r0, uint64_t* r1);

typedef struct {
  const char* name;
  int threads;
  Body body[4];
  int (*wrong)(int i); // whether the results of location I are the ones that must not happen
  int relaxed;         // they may happen
} Litmus;

static const Litmus* test;
static atomic_int started, finished, generation;
static atomic_int over;

static void run(int me) {
  uint64_t* const out0 = me == 0 ? r[0] : me == 1 ? r[1] : me == 2 ? r[0] : r[2];
  uint64_t* const out1 = me == 2 ? r[1] : r[3];

  for (int i = 0; i < Batch; i++) {
    const int k = i * 7 % Batch * Stride; // the prefetcher does not help one side
    test->body[me](&x[k], &y[k], &out0[k / Stride], &out1[k / Stride]);
  }
}

static void startThread(pthread_t* t, void* (*fn)(void*), int me) {
  const int err = pthread_create(t, NULL, fn, (void*)(intptr_t)me);

  if (err) {
    printf("FAIL pthread_create: %s\n", strerror(err));
    exit(1);
  }
}

static void* litmusThread(void* arg) {
  const int me = (int)(intptr_t)arg;

  for (int g = 1;; g++) {
    atomic_fetch_add(&started, 1);
    while (atomic_load_explicit(&generation, memory_order_acquire) < g) {
      if (atomic_load(&over)) {
        return NULL;
      }
    }
    run(me);
    atomic_fetch_add(&finished, 1);
  }
}

static void litmus(const Litmus* t) {
  pthread_t th[4];
  long rounds = 0, wrong = 0;
  int i;
  const uint64_t end = now() + limit;

  test = t;
  atomic_store(&started, 0), atomic_store(&finished, 0), atomic_store(&generation, 0), atomic_store(&over, 0);
  for (i = 0; i < t->threads; i++) {
    startThread(&th[i], litmusThread, i);
  }

  do {
    while (atomic_load(&started) < t->threads * (rounds + 1)) {
      sched_yield();
    }
    memset(x, 0, sizeof x);
    memset(y, 0, sizeof y);
    atomic_fetch_add(&generation, 1);
    while (atomic_load(&finished) < t->threads * (rounds + 1)) {
      sched_yield();
    }
    for (i = 0; i < Batch; i++) {
      wrong += t->wrong(i);
    }
    rounds++;
  } while (now() < end);

  while (atomic_load(&started) < t->threads * (rounds + 1)) {
    sched_yield();
  }
  atomic_store(&over, 1);
  for (i = 0; i < t->threads; i++) {
    pthread_join(th[i], NULL);
  }

  printf("%s: %s%ld of %ld\n", t->name, t->relaxed ? "relaxed " : wrong ? "WRONG " : "", wrong, rounds * Batch);
  failures += wrong && !t->relaxed;
}

// Store buffering: each thread stores to one word and loads the other one. Not both can load 0.
#define SB(name, store0, store1, load0, load1)                                                                         \
  static void name##0(uint64_t * x, uint64_t * y, uint64_t * r0, uint64_t * r1) {                                      \
    uint64_t a = 0;                                                                                                    \
    (void)r1;                                                                                                          \
    ASM(store0 "\n" load0, [a] "+r"(a) : [x] "r"(x), [y] "r"(y), [one] "r"(1ull) : "x9", "x10", "memory");             \
    *r0 = a;                                                                                                           \
  }                                                                                                                    \
  static void name##1(uint64_t * x, uint64_t * y, uint64_t * r0, uint64_t * r1) {                                      \
    uint64_t a = 0;                                                                                                    \
    (void)r1;                                                                                                          \
    ASM(store1 "\n" load1, [a] "+r"(a) : [x] "r"(x), [y] "r"(y), [one] "r"(1ull) : "x9", "x10", "memory");             \
    *r0 = a;                                                                                                           \
  }
SB(sbPlain, "str %[one], [%[x]]", "str %[one], [%[y]]", "ldr %[a], [%[y]]", "ldr %[a], [%[x]]")
SB(sbDmb, "str %[one], [%[x]]\n dmb ish", "str %[one], [%[y]]\n dmb ish", "ldr %[a], [%[y]]", "ldr %[a], [%[x]]")
SB(sbDsb, "str %[one], [%[x]]\n dsb sy", "str %[one], [%[y]]\n dsb sy", "ldr %[a], [%[y]]", "ldr %[a], [%[x]]")
SB(sbOrdered, "stlr %[one], [%[x]]", "stlr %[one], [%[y]]", "ldar %[a], [%[y]]", "ldar %[a], [%[x]]")
SB(sbOrdered32, "stlr %w[one], [%[x]]", "stlr %w[one], [%[y]]", "ldar %w[a], [%[y]]", "ldar %w[a], [%[x]]")
SB(sbOrdered8, "stlrb %w[one], [%[x]]", "stlrb %w[one], [%[y]]", "ldarb %w[a], [%[y]]", "ldarb %w[a], [%[x]]")
SB(sbSwap, "swpal %[one], x9, [%[x]]", "swpal %[one], x9, [%[y]]", "ldar %[a], [%[y]]", "ldar %[a], [%[x]]")
SB(sbExclusive, "1: ldaxr x9, [%[x]]\n stlxr w10, %[one], [%[x]]\n cbnz w10, 1b",
   "1: ldaxr x9, [%[y]]\n stlxr w10, %[one], [%[y]]\n cbnz w10, 1b", "ldar %[a], [%[y]]", "ldar %[a], [%[x]]")

static int bothZero(int i) {
  return !r[0][i] && !r[1][i];
}

// Message passing: a word and then a flag. Whoever sees the flag sees the word.
#define MP(name, store, load)                                                                                          \
  static void name##0(uint64_t * x, uint64_t * y, uint64_t * r0, uint64_t * r1) {                                      \
    (void)r0, (void)r1;                                                                                                \
    ASM(store, : [x] "r"(x), [y] "r"(y), [one] "r"(1ull) : "x9", "x10", "memory");                                     \
  }                                                                                                                    \
  static void name##1(uint64_t * x, uint64_t * y, uint64_t * r0, uint64_t * r1) {                                      \
    uint64_t a = 0, b = 0;                                                                                             \
    ASM(load, [a] "=&r"(a), [b] "=&r"(b) : [x] "r"(x), [y] "r"(y) : "x9", "x10", "memory");                            \
    *r0 = a;                                                                                                           \
    *r1 = b;                                                                                                           \
  }
MP(mpPlain, "str %[one], [%[x]]\n str %[one], [%[y]]", "ldr %[a], [%[y]]\n ldr %[b], [%[x]]")
MP(mpOrdered, "str %[one], [%[x]]\n stlr %[one], [%[y]]", "ldar %[a], [%[y]]\n ldr %[b], [%[x]]")
MP(mpOrdered16, "strh %w[one], [%[x]]\n stlrh %w[one], [%[y]]", "ldarh %w[a], [%[y]]\n ldrh %w[b], [%[x]]")
MP(mpRcpc, "str %[one], [%[x]]\n stlr %[one], [%[y]]", "ldapr %[a], [%[y]]\n ldr %[b], [%[x]]")
MP(mpRcpc2, "str %[one], [%[x]]\n stlur %[one], [%[y], #8]", "ldapur %[a], [%[y], #8]\n ldr %[b], [%[x]]")
MP(mpDmb, "str %[one], [%[x]]\n dmb ishst\n str %[one], [%[y]]", "ldr %[a], [%[y]]\n dmb ishld\n ldr %[b], [%[x]]")
MP(mpAddress, "str %[one], [%[x]]\n dmb ish\n str %[one], [%[y]]",
   "ldr %[a], [%[y]]\n eor x9, %[a], %[a]\n ldr %[b], [%[x], x9]")
MP(mpPair, "stp %[one], %[one], [%[x]]\n stlr %[one], [%[y]]", "ldar %[a], [%[y]]\n ldp x9, %[b], [%[x]]")
MP(mpVector, "dup v0.2d, %[one]\n str q0, [%[x]]\n stlr %[one], [%[y]]",
   "ldar %[a], [%[y]]\n ldr q0, [%[x]]\n mov %[b], v0.d[1]")
MP(mpSwap, "str %[one], [%[x]]\n swpl %[one], x9, [%[y]]", "mov x9, #0\n ldadda x9, %[a], [%[y]]\n ldr %[b], [%[x]]")
MP(mpExclusive, "str %[one], [%[x]]\n 1: ldxr x9, [%[y]]\n stlxr w10, %[one], [%[y]]\n cbnz w10, 1b",
   "ldaxr %[a], [%[y]]\n clrex\n ldr %[b], [%[x]]")

static int flagWithoutWord(int i) {
  return r[1][i] && !r[3][i];
}

// Load buffering: each thread loads one word and stores to the other one. Not both can see the store of the other.
#define LB(name, load, between, store)                                                                                 \
  static void name##0(uint64_t * x, uint64_t * y, uint64_t * r0, uint64_t * r1) {                                      \
    uint64_t a = 0;                                                                                                    \
    (void)r1;                                                                                                          \
    ASM(load " %[a], [%[x]]\n" between "\n" store " x10, [%[y]]", [a] "=&r"(a) : [x] "r"(x), [y] "r"(y)                \
        : "x9", "x10", "memory");                                                                                      \
    *r0 = a;                                                                                                           \
  }                                                                                                                    \
  static void name##1(uint64_t * x, uint64_t * y, uint64_t * r0, uint64_t * r1) {                                      \
    name##0(y, x, r0, r1);                                                                                             \
  }
LB(lbPlain, "ldr", "mov x10, #1", "str")
LB(lbData, "ldr", "eor x9, %[a], %[a]\n add x10, x9, #1", "str")
LB(lbOrdered, "ldar", "mov x10, #1", "str")
LB(lbRelease, "ldr", "mov x10, #1", "stlr")

static int bothOne(int i) {
  return r[0][i] && r[1][i];
}

// Independent reads of independent writes: two threads store, and two others load both words in another order. They
// must agree which store came first.
// The two that store have no results: they must not write to the same arrays.
#define STORE(name, text)                                                                                              \
  static void name(uint64_t* x, uint64_t* y, uint64_t* r0, uint64_t* r1) {                                            \
    (void)r0, (void)r1;                                                                                                \
    ASM(text, : [x] "r"(x), [y] "r"(y), [one] "r"(1ull) : "memory");                                                   \
  }
STORE(iriwStoreX, "stlr %[one], [%[x]]")
STORE(iriwStoreY, "stlr %[one], [%[y]]")
static uint64_t iriw[4][Batch];
#define IRIW(name, load)                                                                                               \
  static void name##2(uint64_t * x, uint64_t * y, uint64_t * r0, uint64_t * r1) {                                      \
    (void)r1;                                                                                                          \
    ASM(load, [a] "=&r"(iriw[0][r0 - r[0]]), [b] "=&r"(iriw[1][r0 - r[0]]) : [x] "r"(x), [y] "r"(y) : "memory");       \
  }                                                                                                                    \
  static void name##3(uint64_t * x, uint64_t * y, uint64_t * r0, uint64_t * r1) {                                      \
    (void)r1;                                                                                                          \
    ASM(load, [a] "=&r"(iriw[2][r0 - r[2]]), [b] "=&r"(iriw[3][r0 - r[2]]) : [x] "r"(y), [y] "r"(x) : "memory");       \
  }
IRIW(iriwOrdered, "ldar %[a], [%[x]]\n ldar %[b], [%[y]]")
IRIW(iriwDmb, "ldr %[a], [%[x]]\n dmb ish\n ldr %[b], [%[y]]")

static int otherOrder(int i) {
  return iriw[0][i] && !iriw[1][i] && iriw[2][i] && !iriw[3][i];
}

static const Litmus tests[] = {
    {"store buffering, plain", 2, {sbPlain0, sbPlain1}, bothZero, 1},
    {"store buffering, dmb ish", 2, {sbDmb0, sbDmb1}, bothZero, 0},
    {"store buffering, dsb sy", 2, {sbDsb0, sbDsb1}, bothZero, 0},
    {"store buffering, stlr and ldar", 2, {sbOrdered0, sbOrdered1}, bothZero, 0},
    {"store buffering, stlr and ldar, 4 bytes", 2, {sbOrdered320, sbOrdered321}, bothZero, 0},
    {"store buffering, stlrb and ldarb", 2, {sbOrdered80, sbOrdered81}, bothZero, 0},
    {"store buffering, swpal", 2, {sbSwap0, sbSwap1}, bothZero, 0},
    {"store buffering, ldaxr and stlxr", 2, {sbExclusive0, sbExclusive1}, bothZero, 0},
    {"message passing, plain", 2, {mpPlain0, mpPlain1}, flagWithoutWord, 1},
    {"message passing, stlr and ldar", 2, {mpOrdered0, mpOrdered1}, flagWithoutWord, 0},
    {"message passing, stlrh and ldarh", 2, {mpOrdered160, mpOrdered161}, flagWithoutWord, 0},
    {"message passing, stlr and ldapr", 2, {mpRcpc0, mpRcpc1}, flagWithoutWord, 0},
    {"message passing, stlur and ldapur", 2, {mpRcpc20, mpRcpc21}, flagWithoutWord, 0},
    {"message passing, dmb ishst and ishld", 2, {mpDmb0, mpDmb1}, flagWithoutWord, 0},
    {"message passing, address dependency", 2, {mpAddress0, mpAddress1}, flagWithoutWord, 0},
    {"message passing, stp and ldp", 2, {mpPair0, mpPair1}, flagWithoutWord, 0},
    {"message passing, vector", 2, {mpVector0, mpVector1}, flagWithoutWord, 0},
    {"message passing, swpl and ldadda", 2, {mpSwap0, mpSwap1}, flagWithoutWord, 0},
    {"message passing, stlxr and ldaxr", 2, {mpExclusive0, mpExclusive1}, flagWithoutWord, 0},
    {"load buffering, plain", 2, {lbPlain0, lbPlain1}, bothOne, 1},
    {"load buffering, data dependency", 2, {lbData0, lbData1}, bothOne, 0},
    {"load buffering, ldar", 2, {lbOrdered0, lbOrdered1}, bothOne, 0},
    {"load buffering, stlr", 2, {lbRelease0, lbRelease1}, bothOne, 0},
    {"independent reads, ldar", 4, {iriwStoreX, iriwStoreY, iriwOrdered2, iriwOrdered3}, otherOrder, 0},
    {"independent reads, dmb ish", 4, {iriwStoreX, iriwStoreY, iriwDmb2, iriwDmb3}, otherOrder, 0},
};

// ---- Tests with one location ----

static struct {
  uint64_t word[2] __attribute__((aligned(128)));
  uint64_t other[16];
} cell;
static atomic_long count, bad;
static void (*worker)(int me);

static void* workerThread(void* arg) {
  while (!atomic_load(&over)) {
    worker((int)(intptr_t)arg);
  }
  return NULL;
}

static int relaxed; // the next test may fail

static void many(const char* name, int threads, void (*fn)(int), long (*check)(void)) {
  pthread_t th[16];
  int i;

  memset(&cell, 0, sizeof cell);
  atomic_store(&count, 0), atomic_store(&bad, 0), atomic_store(&over, 0);
  worker = fn;
  for (i = 0; i < threads; i++) {
    startThread(&th[i], workerThread, i);
  }
  usleep((useconds_t)limit * 1000);
  atomic_store(&over, 1);
  for (i = 0; i < threads; i++) {
    pthread_join(th[i], NULL);
  }

  const long wrong = atomic_load(&bad) + (check ? check() : 0), done = atomic_load(&count);
  printf("%s: %s%ld of %ld\n", name, !done ? "NOTHING DONE " : relaxed ? "relaxed " : wrong ? "WRONG " : "", wrong, done);
  failures += !done || (wrong && !relaxed);
}

// Every thread adds 1 to the word, 1000 times per call. No addition may get lost.
#define ADD(name, text)                                                                                                \
  static void name(int me) {                                                                                           \
    (void)me;                                                                                                          \
    for (int i = 0; i < 1000; i++) {                                                                                   \
      ASM(text, : [p] "r"(cell.word), [one] "r"(1ull) : "x2", "x3", "x4", "x5", "x9", "x10", "x11", "cc", "memory");   \
    }                                                                                                                  \
    atomic_fetch_add(&count, 1000);                                                                                    \
  }
#define EXCLUSIVE(s, r) "1: ldxr" s " " r "9, [%[p]]\n add " r "9, " r "9, #1\n stxr" s " w10, " r "9, [%[p]]\n cbnz w10, 1b"
#define SWAP(s, r)                                                                                                     \
  "ldr" s " " r "9, [%[p]]\n 1: mov " r "10, " r "9\n add " r "11, " r "9, #1\n cas" s " " r "9, " r "11, [%[p]]\n cmp " r \
  "9, " r "10\n b.ne 1b"
ADD(add8, "ldaddb %w[one], w9, [%[p]]")
ADD(add16, "ldaddh %w[one], w9, [%[p]]")
ADD(add32, "ldadd %w[one], w9, [%[p]]")
ADD(add64, "stadd %[one], [%[p]]")
ADD(exclusive8, EXCLUSIVE("b", "w"))
ADD(exclusive16, EXCLUSIVE("h", "w"))
ADD(exclusive32, EXCLUSIVE("", "w"))
ADD(exclusive64, EXCLUSIVE("", "x"))
ADD(exclusive128, "1: ldxp x2, x3, [%[p]]\n adds x2, x2, #1\n sub x3, x3, #1\n stxp w10, x2, x3, [%[p]]\n cbnz w10, 1b")
ADD(cas8, SWAP("b", "w"))
ADD(cas16, SWAP("h", "w"))
ADD(cas32, SWAP("", "w"))
ADD(cas64, SWAP("", "x"))
ADD(cas128, "ldp x2, x3, [%[p]]\n 1: mov x9, x2\n mov x10, x3\n add x4, x2, #1\n sub x5, x3, #1\n"
            " casp x2, x3, x4, x5, [%[p]]\n cmp x2, x9\n ccmp x3, x10, #0, eq\n b.ne 1b")

static void addMixed(int me) {
  (me % 3 == 0 ? exclusive32 : me % 3 == 1 ? add32 : cas32)(me);
}

static long lost8(void) {
  return (uint8_t)cell.word[0] != (uint8_t)atomic_load(&count) || cell.word[0] >> 8;
}
static long lost16(void) {
  return (uint16_t)cell.word[0] != (uint16_t)atomic_load(&count) || cell.word[0] >> 16;
}
static long lost32(void) {
  return (uint32_t)cell.word[0] != (uint32_t)atomic_load(&count) || cell.word[0] >> 32;
}
static long lost64(void) {
  return cell.word[0] != (uint64_t)atomic_load(&count);
}
static long lost128(void) {
  return cell.word[0] != (uint64_t)atomic_load(&count) || cell.word[1] != (uint64_t)-atomic_load(&count);
}

// Thread 0 stores a new upper half without an atomic instruction. The others add to the lower half with exclusives:
// their store must fail if the word has changed since the load, or the store of thread 0 gets lost.
static void plainStores(int me) {
  static uint64_t mine;
  uint64_t v;

  if (me) {
    for (int i = 0; i < 100; i++) {
      ASM("1: ldxr x9, [%0]\n add x9, x9, #1\n stxr w10, x9, [%0]\n cbnz w10, 1b", : "r"(cell.word) : "x9", "x10", "memory");
    }
    return;
  }

  mine++;
  ASM("str %1, [%0]", : "r"(cell.word), "r"(mine << 32) : "memory");
  for (int i = 0; i < 20; i++) {
    ASM("ldr %0, [%1]", "=r"(v) : "r"(cell.word) : "memory");
    atomic_fetch_add(&bad, v >> 32 != mine);
  }
  atomic_fetch_add(&count, 1);
}

// Two halves that are always written together. An aligned pair is one access since Armv8.4, but dynarmic makes two of
// it, unless it has the barriers with which compilers write an atomic load or store.
#define WHOLE(name, store, load)                                                                                       \
  static void name(int me) {                                                                                           \
    long wrong = 0;                                                                                                    \
    for (uint64_t i = 1; i <= 1000; i++) {                                                                             \
      uint64_t a, b, v = i << 8 | (uint64_t)me;                                                                        \
      if (me % 2) {                                                                                                    \
        ASM(store, : [p] "r"(cell.word), [v] "r"(v) : "x2", "x3", "x4", "x5", "x9", "x10", "v0", "v1", "cc", "memory"); \
      } else {                                                                                                         \
        ASM(load, [a] "=&r"(a), [b] "=&r"(b) : [p] "r"(cell.word)                                                      \
            : "x2", "x3", "x4", "x5", "x9", "x10", "v0", "v1", "cc", "memory");                                        \
        wrong += a != b;                                                                                               \
      }                                                                                                                \
    }                                                                                                                  \
    atomic_fetch_add(&count, 1000);                                                                                    \
    atomic_fetch_add(&bad, wrong);                                                                                     \
  }
WHOLE(wholePlain, "stp %[v], %[v], [%[p]]", "ldp %[a], %[b], [%[p]]")
WHOLE(wholePair, "dmb ish\n stp %[v], %[v], [%[p]]", "ldp %[a], %[b], [%[p]]\n dmb ishld")
WHOLE(wholeVector, "dup v0.2d, %[v]\n str q0, [%[p]]", "ldr q0, [%[p]]\n mov %[a], v0.d[0]\n mov %[b], v0.d[1]")
WHOLE(wholeVectorPair, "dup v0.2d, %[v]\n stp q0, q0, [%[p]]", "ldp q0, q1, [%[p]]\n mov %[a], v0.d[0]\n mov %[b], v0.d[1]")
WHOLE(wholeExclusive, "1: ldxp x9, x10, [%[p]]\n stxp w9, %[v], %[v], [%[p]]\n cbnz w9, 1b",
      "1: ldxp %[a], %[b], [%[p]]\n stxp w9, %[a], %[b], [%[p]]\n cbnz w9, 1b")
WHOLE(wholeSwap, "1: ldp x2, x3, [%[p]]\n mov x9, x2\n mov x4, %[v]\n mov x5, %[v]\n caspal x2, x3, x4, x5, [%[p]]\n cmp x2, x9\n b.ne 1b",
      "mov x2, #0\n mov x3, #0\n mov x4, #0\n mov x5, #0\n caspal x2, x3, x4, x5, [%[p]]\n mov %[a], x2\n mov %[b], x3")

// One thread counts up, and the others must never see an older value after a newer one.
static void coherence(int me) {
  static uint64_t next;
  uint64_t a = 0, b = 0;

  for (int i = 0; i < 1000; i++) {
    if (!me) {
      ASM("str %1, [%0]", : "r"(cell.word), "r"(++next) : "memory");
    } else {
      ASM("ldr %0, [%2]\n ldr %1, [%2]", "=&r"(a), "=&r"(b) : "r"(cell.word) : "memory");
      if (b < a) {
        atomic_fetch_add(&bad, 1);
      }
    }
  }
  atomic_fetch_add(&count, 1000);
}

// Locks around two plain words, which stay equal.
#define LOCK(name, lock, unlock)                                                                                       \
  static void name(int me) {                                                                                           \
    volatile uint64_t* const v = &cell.other[8];                                                                       \
    long wrong = 0;                                                                                                    \
    (void)me;                                                                                                          \
    for (int i = 0; i < 100; i++) {                                                                                    \
      ASM(lock, : [p] "r"(cell.word), [one] "r"(1ull) : "x9", "x10", "x11", "cc", "memory");                           \
      const uint64_t a = v[0];                                                                                         \
      v[0] = a + 1;                                                                                                    \
      wrong += v[1] != a;                                                                                              \
      v[1] = a + 1;                                                                                                    \
      ASM(unlock, : [p] "r"(cell.word), [one] "r"(1ull) : "x9", "x10", "x11", "cc", "memory");                         \
    }                                                                                                                  \
    atomic_fetch_add(&count, 100);                                                                                     \
    atomic_fetch_add(&bad, wrong);                                                                                     \
  }
LOCK(lockExclusive, "1: ldaxr w9, [%[p]]\n cbnz w9, 2f\n stxr w9, %w[one], [%[p]]\n cbz w9, 3f\n 2: yield\n b 1b\n 3:",
     "stlr wzr, [%[p]]")
LOCK(lockSwap, "1: swpa %w[one], w9, [%[p]]\n cbnz w9, 1b", "stlr wzr, [%[p]]")
LOCK(lockCas, "1: mov w9, #0\n casa w9, %w[one], [%[p]]\n cbnz w9, 1b", "mov w9, #1\n casl w9, wzr, [%[p]]")

static long lostOther(void) {
  return cell.other[8] != (uint64_t)atomic_load(&count);
}

int main(int argc, char** argv) {
  size_t i;

  setvbuf(stdout, NULL, _IOLBF, 0);
  if (argc > 1) {
    limit = strtoull(argv[1], NULL, 10);
  }

  for (i = 0; i < sizeof tests / sizeof *tests; i++) {
    litmus(&tests[i]);
  }

  many("additions, ldaddb", 4, add8, lost8);
  many("additions, ldaddh", 4, add16, lost16);
  many("additions, ldadd, 4 bytes", 4, add32, lost32);
  many("additions, stadd, 8 bytes", 4, add64, lost64);
  many("additions, ldxrb", 4, exclusive8, lost8);
  many("additions, ldxrh", 4, exclusive16, lost16);
  many("additions, ldxr, 4 bytes", 4, exclusive32, lost32);
  many("additions, ldxr, 8 bytes", 4, exclusive64, lost64);
  many("additions, ldxp", 4, exclusive128, lost128);
  many("additions, casb", 4, cas8, lost8);
  many("additions, cash", 4, cas16, lost16);
  many("additions, cas, 4 bytes", 4, cas32, lost32);
  many("additions, cas, 8 bytes", 4, cas64, lost64);
  many("additions, casp", 4, cas128, lost128);
  many("additions, ldxr, ldadd and cas", 6, addMixed, lost32);
  many("exclusives and plain stores", 3, plainStores, NULL);
  relaxed = 1;
  many("16 bytes, stp and ldp", 4, wholePlain, NULL);
  relaxed = 0;
  many("16 bytes, stp and ldp with barriers", 4, wholePair, NULL);
  many("16 bytes, str and ldr of a vector", 4, wholeVector, NULL);
  many("16 bytes, stp and ldp of vectors", 4, wholeVectorPair, NULL);
  many("16 bytes, ldxp and stxp", 4, wholeExclusive, NULL);
  many("16 bytes, casp", 4, wholeSwap, NULL);
  many("coherence", 3, coherence, NULL);
  many("lock, ldaxr and stxr", 4, lockExclusive, lostOther);
  many("lock, swpa", 4, lockSwap, lostOther);
  many("lock, casa", 4, lockCas, lostOther);
  return failures != 0;
}
