// The __atomic_* functions of libSystem, called through their symbols so that the compiler cannot expand them in place:
// their results, what compare_exchange writes, the bytes next to the object, threads that mix the calls with atomics
// expanded in place on the same variable, and fork while other threads hold the locks. The same values as on macOS,
// except that a child of fork hangs there if another thread held a lock.
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "watchos-processes.h"

static int failed;

#define CHECK(c)                                            \
  do {                                                      \
    if (!(c)) {                                             \
      printf("atomic-library: line %d: %s\n", __LINE__, #c); \
      failed = 1;                                           \
    }                                                       \
  } while (0)

#define SIZED(n, type)                                                                                             \
  type load##n(const volatile void*, int) __asm("___atomic_load_" #n);                                             \
  void store##n(volatile void*, type, int) __asm("___atomic_store_" #n);                                           \
  type exchange##n(volatile void*, type, int) __asm("___atomic_exchange_" #n);                                     \
  bool cas##n(volatile void*, void*, type, int, int) __asm("___atomic_compare_exchange_" #n);                      \
  type add##n(volatile void*, type, int) __asm("___atomic_fetch_add_" #n);                                         \
  type sub##n(volatile void*, type, int) __asm("___atomic_fetch_sub_" #n);                                         \
  type and##n(volatile void*, type, int) __asm("___atomic_fetch_and_" #n);                                         \
  type or##n(volatile void*, type, int) __asm("___atomic_fetch_or_" #n);                                           \
  type xor##n(volatile void*, type, int) __asm("___atomic_fetch_xor_" #n);                                         \
                                                                                                                   \
  /* In read-only memory: a compare_exchange that succeeds must not write `expected`. */                           \
  static const type constant##n = (type)0x1122334455667788ull;                                                     \
                                                                                                                   \
  static void sized##n(void) {                                                                                     \
    struct {                                                                                                       \
      _Alignas(8) unsigned char before[8];                                                                         \
      _Alignas(8) type v;                                                                                          \
      unsigned char after[8];                                                                                      \
    } box;                                                                                                         \
    const type a = (type)0x1122334455667788ull, b = (type)0xf0e1d2c3b4a59687ull, max = (type)-1;                   \
    type expected;                                                                                                 \
                                                                                                                   \
    memset(&box, 0xa5, sizeof box);                                                                                \
    for (int order = 0; order <= 5; order++) {                                                                     \
      store##n(&box.v, a, order);                                                                                  \
      CHECK(box.v == a && load##n(&box.v, order) == a);                                                            \
    }                                                                                                              \
    CHECK(exchange##n(&box.v, b, 5) == a && box.v == b);                                                           \
    expected = b;                                                                                                  \
    CHECK(cas##n(&box.v, &expected, a, 5, 0) && box.v == a && expected == b);                                      \
    expected = b;                                                                                                  \
    CHECK(!cas##n(&box.v, &expected, max, 5, 5) && box.v == a && expected == a);                                   \
    CHECK(cas##n(&box.v, (void*)&constant##n, b, 5, 5) && box.v == b);                                             \
    store##n(&box.v, max, 5);                                                                                      \
    CHECK(add##n(&box.v, 2, 5) == max && box.v == 1);                                                              \
    CHECK(sub##n(&box.v, 2, 5) == 1 && box.v == max);                                                              \
    CHECK(and##n(&box.v, a, 5) == max && box.v == a);                                                              \
    CHECK(or##n(&box.v, b, 5) == a && box.v == (type)(a | b));                                                     \
    CHECK(xor##n(&box.v, max, 5) == (type)(a | b) && box.v == (type) ~(a | b));                                    \
    for (int i = 0; i < 8; i++)                                                                                    \
      CHECK(box.before[i] == 0xa5 && box.after[i] == 0xa5);                                                        \
    for (size_t i = sizeof(type); i < 8; i++)                                                                      \
      CHECK(((unsigned char*)&box.v)[i] == 0xa5);                                                                  \
  }

SIZED(1, uint8_t)
SIZED(2, uint16_t)
SIZED(4, uint32_t)
SIZED(8, uint64_t)

// The functions for any size.
void load_any(size_t, const volatile void*, void*, int) __asm("___atomic_load");
void store_any(size_t, volatile void*, const void*, int) __asm("___atomic_store");
void exchange_any(size_t, volatile void*, const void*, void*, int) __asm("___atomic_exchange");
bool cas_any(size_t, volatile void*, void*, const void*, int, int) __asm("___atomic_compare_exchange");

enum { LARGEST = 100, ROOM = 128 };
static const _Alignas(16) unsigned char zeros[ROOM];

// The object and the caller's buffers are `offset` bytes after a 16 byte boundary. Every byte around them must survive.
static void any_size(size_t size, size_t offset) {
  _Alignas(16) unsigned char object[ROOM], result[ROOM], expected[ROOM], a[ROOM], b[ROOM];
  unsigned char *v = object + offset, *r = result + offset, *e = expected + offset, *x = a + offset, *y = b + offset;
  const int before = failed;

  memset(object, 0xa5, ROOM);
  memset(result, 0x5a, ROOM);
  memset(expected, 0x5a, ROOM);
  for (size_t i = 0; i < ROOM; i++) {
    a[i] = (unsigned char)(i + 1);
    b[i] = (unsigned char)(200 - i);
  }

  store_any(size, v, x, 5);
  CHECK(!memcmp(v, x, size));
  load_any(size, v, r, 5);
  CHECK(!memcmp(r, x, size));
  exchange_any(size, v, y, r, 5);
  CHECK(!memcmp(r, x, size) && !memcmp(v, y, size));
  exchange_any(size, v, x, r, 5);
  CHECK(!memcmp(r, y, size) && !memcmp(v, x, size));
  memcpy(e, x, size);
  CHECK(cas_any(size, v, e, y, 5, 0) && !memcmp(v, y, size) && !memcmp(e, x, size));
  if (size) {
    CHECK(!cas_any(size, v, e, x, 5, 5) && !memcmp(v, y, size) && !memcmp(e, y, size));
    memcpy(e, y, size);
    e[size - 1]++; // the last byte counts
    CHECK(!cas_any(size, v, e, x, 5, 5) && !memcmp(v, y, size) && !memcmp(e, y, size));
  } else {
    CHECK(cas_any(size, v, e, x, 5, 5));
  }
  // `expected` in read-only memory: a compare_exchange that succeeds must not write it.
  store_any(size, v, zeros, 5);
  CHECK(cas_any(size, v, (void*)zeros, x, 5, 5) && !memcmp(v, x, size));

  for (size_t i = 0; i < ROOM; i++) {
    if (i >= offset && i < offset + size)
      continue;
    CHECK(object[i] == 0xa5 && result[i] == 0x5a && expected[i] == 0x5a);
  }
  if (failed && !before)
    printf("atomic-library: size %d, offset %d\n", (int)size, (int)offset);
}

static void any_sizes(void) {
  static const size_t sizes[] = {0, 1, 2, 3, 4, 8, 12, 16, 24, 40, LARGEST};

  for (size_t i = 0; i < sizeof sizes / sizeof *sizes; i++) {
    any_size(sizes[i], 0);
    any_size(sizes[i], 1);
    any_size(sizes[i], 4);
    any_size(sizes[i], 8);
  }
}

// An object whose fields are equal unless the threads see a part of another value.
struct fields {
  uint64_t f[5];
};
static struct fields shared;

static bool consistent(const struct fields* v) {
  for (int i = 1; i < 5; i++)
    if (v->f[i] != v->f[0])
      return false;
  return true;
}

enum { THREADS = 4, ROUNDS = 3000 };

static _Alignas(8) uint8_t sum1;
static _Alignas(8) uint16_t sum2;
static _Alignas(8) uint32_t sum4;
static _Alignas(8) uint64_t sum8, sum8cas;

// Half of the threads call the functions, the other half expands the atomics in place. For the 8 byte sum with
// compare_exchange, one thread calls the function for any size instead of the one with a size.
static void* adder(void* arg) {
  const bool call = (uintptr_t)arg & 1;
  const uint64_t step8 = 0x100000001ull; // carries from the low to the high half

  for (int i = 0; i < ROUNDS; i++) {
    if (call) {
      add1(&sum1, 1, 5);
      add2(&sum2, 1, 5);
      add4(&sum4, 1, 5);
      add8(&sum8, step8, 5);
      uint64_t expected = load8(&sum8cas, 5);
      if ((uintptr_t)arg & 2) {
        uint64_t desired;
        do
          desired = expected + step8;
        while (!cas_any(8, &sum8cas, &expected, &desired, 5, 5));
      } else {
        while (!cas8(&sum8cas, &expected, expected + step8, 5, 5)) {
        }
      }
    } else {
      __atomic_fetch_add(&sum1, 1, __ATOMIC_SEQ_CST);
      __atomic_fetch_add(&sum2, 1, __ATOMIC_SEQ_CST);
      __atomic_fetch_add(&sum4, 1, __ATOMIC_SEQ_CST);
      __atomic_fetch_add(&sum8, step8, __ATOMIC_SEQ_CST);
      __atomic_fetch_add(&sum8cas, step8, __ATOMIC_SEQ_CST);
    }
  }
  return NULL;
}

static void* exchanger(void* arg) {
  struct fields mine, seen;

  for (int i = 0; i < ROUNDS; i++) {
    for (int k = 0; k < 5; k++)
      mine.f[k] = (uintptr_t)arg * ROUNDS + i;
    exchange_any(sizeof shared, &shared, &mine, &seen, 5);
    CHECK(consistent(&seen));
    load_any(sizeof shared, &shared, &seen, 5);
    CHECK(consistent(&seen));
    cas_any(sizeof shared, &shared, &seen, &mine, 5, 5);
    CHECK(consistent(&seen));
    store_any(sizeof shared, &shared, &mine, 5);
  }
  return NULL;
}

static void run_threads(void* (*f)(void*)) {
  pthread_t t[THREADS];
  for (int i = 0; i < THREADS; i++)
    CHECK(pthread_create(&t[i], NULL, f, (void*)(uintptr_t)i) == 0);
  for (int i = 0; i < THREADS; i++)
    CHECK(pthread_join(t[i], NULL) == 0);
}

static void threads(void) {
  const int n = THREADS * ROUNDS;

  run_threads(adder);
  run_threads(exchanger);
  CHECK(sum1 == (uint8_t)n && sum2 == (uint16_t)n && sum4 == (uint32_t)n);
  CHECK(sum8 == (uint64_t)n * 0x100000001ull && sum8cas == sum8);
}

// Large, so that a thread holds the lock for most of its time.
static struct large {
  uint64_t f[2048];
} large;
static volatile int stop;

static void* holder(void* arg) {
  struct large mine;

  memset(&mine, (int)(uintptr_t)arg, sizeof mine);
  while (!__atomic_load_n(&stop, __ATOMIC_SEQ_CST))
    exchange_any(sizeof large, &large, &mine, &mine, 5);
  return NULL;
}

// The child has only the forking thread, so a lock that another thread held at the fork would stay held. The library
// does not deliver signals to a thread that waits for one of its locks: the parent kills a child that hangs.
static void forks(void) {
  pthread_t t[2];
  struct large seen;

  for (int i = 0; i < 2; i++)
    CHECK(pthread_create(&t[i], NULL, holder, (void*)(uintptr_t)(i + 1)) == 0);
  for (int i = 0; i < 20 && !failed; i++) {
    const pid_t child = fork();

    if (child == 0) {
      load_any(sizeof large, &large, &seen, 5);
      store_any(sizeof large, &large, &seen, 5);
      _exit(seen.f[0] == seen.f[2047] ? 0 : 1);
    }
    CHECK(child > 0);
    int status = -1, waited = 0;
    while (child > 0 && waitpid(child, &status, WNOHANG) == 0 && waited++ < 1000)
      usleep(10000);
    CHECK(status == 0);
    if (status == -1 && child > 0) {
      kill(child, SIGKILL);
      waitpid(child, &status, 0);
    }
  }
  __atomic_store_n(&stop, 1, __ATOMIC_SEQ_CST);
  for (int i = 0; i < 2; i++)
    CHECK(pthread_join(t[i], NULL) == 0);
}

int main(void) {
  sized1();
  sized2();
  sized4();
  sized8();
  any_sizes();
  threads();
  forks();
  if (!failed)
    puts("atomic-library: ok");
  return failed;
}
