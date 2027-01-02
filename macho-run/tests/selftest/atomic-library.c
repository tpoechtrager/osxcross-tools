// The __atomic_* functions of libSystem, called through their symbols so that the compiler cannot expand them in place:
// their results, what compare_exchange writes, the bytes next to the object, and threads that mix the calls with atomics
// expanded in place on the same variable. The same values as on macOS.
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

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

enum { THREADS = 4, ROUNDS = 3000 };

static _Alignas(8) uint8_t sum1;
static _Alignas(8) uint16_t sum2;
static _Alignas(8) uint32_t sum4;
static _Alignas(8) uint64_t sum8, sum8cas;

// Half of the threads call the functions, the other half expands the atomics in place.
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
      while (!cas8(&sum8cas, &expected, expected + step8, 5, 5)) {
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

static void threads(void) {
  pthread_t t[THREADS];
  const int n = THREADS * ROUNDS;

  for (int i = 0; i < THREADS; i++)
    CHECK(pthread_create(&t[i], NULL, adder, (void*)(uintptr_t)i) == 0);
  for (int i = 0; i < THREADS; i++)
    CHECK(pthread_join(t[i], NULL) == 0);
  CHECK(sum1 == (uint8_t)n && sum2 == (uint16_t)n && sum4 == (uint32_t)n);
  CHECK(sum8 == (uint64_t)n * 0x100000001ull && sum8cas == sum8);
}

int main(void) {
  sized1();
  sized2();
  sized4();
  sized8();
  threads();
  if (!failed)
    puts("atomic-library: ok");
  return failed;
}
