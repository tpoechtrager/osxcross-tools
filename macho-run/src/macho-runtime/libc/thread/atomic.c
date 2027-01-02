/* Copyright (C) 2027 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The __atomic_* functions of Apple's libSystem, which compilers call for the atomics that they do not expand in place
   (https://gcc.gnu.org/wiki/Atomic/GCCMM/LIbrary). iOS 4.2 has none, so armv6 does not use this file.

   build.sh compiles it once for every function, with -DOP_<operation> and -DSIZE=<bytes>: a program that defines one of
   them itself must not get a second one from libc.a. SIZE 0 are the functions for any size and their locks. Every
   memory order is done as sequentially consistent.

   The functions with a size never take a lock: programs also expand the atomics in place on the same variable, and use
   them in memory that processes share. So each must expand in place here too, or it would call itself. The functions
   for any size do the same for a variable that has such a size and is aligned to it, and take a lock for all others. */
#include <mrun-fork.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ORDER __ATOMIC_SEQ_CST

#if SIZE == 0

/* A variable always has the same lock, whichever of the functions is called for it. */
#define LOCKS 16
extern volatile int mrun_atomic_locks[LOCKS];

#if defined(OP_locks)
volatile int mrun_atomic_locks[LOCKS];

/* fork takes them like the other locks of the library (mrun-fork.h). */
#define ENTRY(i) {&mrun_atomic_locks[i], MRUN_RANK_ATOMIC}
#define ENTRIES(i) ENTRY(i), ENTRY(i + 1), ENTRY(i + 2), ENTRY(i + 3)
__attribute__((used, section("__DATA,__mrun_forklock"))) static struct mrun_fork_lock fork_locks[LOCKS] = {
    ENTRIES(0), ENTRIES(4), ENTRIES(8), ENTRIES(12)};
#else
/* Only address bits below 12: memory that is mapped twice must have the same lock at both addresses, and they differ
   by a multiple of the page size, which is at least 4096. */
static inline volatile int* lock_of(const volatile void* p) {
  uintptr_t a = (uintptr_t)p;

  return &mrun_atomic_locks[((a >> 4) ^ (a >> 8)) % LOCKS];
}

/* Under a lock, memcpy would call foreign code: the program can define or interpose it, and the libsystem image calls
   it through dyld/interposable.c, where a thread can be preempted and get signals. */
typedef uintptr_t __attribute__((aligned(1), may_alias)) word;

static void copy(void* to, const void* from, size_t n) {
  unsigned char* d = to;
  const unsigned char* s = from;

  for (; n >= sizeof(word); n -= sizeof(word), d += sizeof(word), s += sizeof(word))
    *(word*)d = *(const word*)s;
  while (n--)
    *d++ = *s++;
}

typedef uint64_t __attribute__((aligned(8))) aligned_uint64;

/* Clang expands 16 byte atomics in place on the targets that have __int128 (x86_64, arm64, arm64_32). */
#ifdef __SIZEOF_INT128__
#define IN_PLACE_16(OPERATION) \
  if (size == 16 && !((uintptr_t)p & 15)) \
    OPERATION(unsigned __int128)
#else
#define IN_PLACE_16(OPERATION)
#endif
/* OPERATION returns from the function. */
#define IN_PLACE(OPERATION)              \
  if (size == 1)                         \
    OPERATION(uint8_t)                   \
  if (size == 2 && !((uintptr_t)p & 1))  \
    OPERATION(uint16_t)                  \
  if (size == 4 && !((uintptr_t)p & 3))  \
    OPERATION(uint32_t)                  \
  if (size == 8 && !((uintptr_t)p & 7))  \
    OPERATION(aligned_uint64)            \
  IN_PLACE_16(OPERATION)

/* The other arguments are the caller's and need no alignment, so they are copied. */
#if defined(OP_load)
void atomic_load_any(size_t size, const volatile void* p, void* result, int order) __asm("___atomic_load");

void atomic_load_any(size_t size, const volatile void* p, void* result, int order) {
  (void)order;
#define LOAD(type)                                           \
  {                                                          \
    type v = __atomic_load_n((const volatile type*)p, ORDER); \
    __builtin_memcpy(result, &v, sizeof(v));                 \
    return;                                                  \
  }
  IN_PLACE(LOAD)

  volatile int* lock = lock_of(p);
  mrun_lock(lock);
  copy(result, (const void*)p, size);
  mrun_unlock(lock);
}
#elif defined(OP_store)
void atomic_store_any(size_t size, volatile void* p, const void* desired, int order) __asm("___atomic_store");

void atomic_store_any(size_t size, volatile void* p, const void* desired, int order) {
  (void)order;
#define STORE(type)                              \
  {                                              \
    type v;                                      \
    __builtin_memcpy(&v, desired, sizeof(v));    \
    __atomic_store_n((volatile type*)p, v, ORDER); \
    return;                                      \
  }
  IN_PLACE(STORE)

  volatile int* lock = lock_of(p);
  mrun_lock(lock);
  copy((void*)p, desired, size);
  mrun_unlock(lock);
}
#elif defined(OP_exchange)
void atomic_exchange_any(size_t size, volatile void* p, const void* desired, void* result,
                         int order) __asm("___atomic_exchange");

void atomic_exchange_any(size_t size, volatile void* p, const void* desired, void* result, int order) {
  (void)order;
#define EXCHANGE(type)                                        \
  {                                                           \
    type v;                                                   \
    __builtin_memcpy(&v, desired, sizeof(v));                 \
    v = __atomic_exchange_n((volatile type*)p, v, ORDER);     \
    __builtin_memcpy(result, &v, sizeof(v));                  \
    return;                                                   \
  }
  IN_PLACE(EXCHANGE)

  volatile int* lock = lock_of(p);
  mrun_lock(lock);
  copy(result, (const void*)p, size);
  copy((void*)p, desired, size);
  mrun_unlock(lock);
}
#elif defined(OP_compare_exchange)
static bool equal_bytes(const void* a, const void* b, size_t n) {
  const unsigned char* x = a;
  const unsigned char* y = b;

  for (; n >= sizeof(word); n -= sizeof(word), x += sizeof(word), y += sizeof(word))
    if (*(const word*)x != *(const word*)y)
      return false;
  while (n--)
    if (*x++ != *y++)
      return false;
  return true;
}

bool atomic_compare_exchange_any(size_t size, volatile void* p, void* expected, const void* desired, int success,
                                 int failure) __asm("___atomic_compare_exchange");

bool atomic_compare_exchange_any(size_t size, volatile void* p, void* expected, const void* desired, int success,
                                 int failure) {
  (void)success;
  (void)failure;
#define COMPARE_EXCHANGE(type)                                                                \
  {                                                                                           \
    type found, v;                                                                            \
    __builtin_memcpy(&found, expected, sizeof(found));                                        \
    __builtin_memcpy(&v, desired, sizeof(v));                                                 \
    if (__atomic_compare_exchange_n((volatile type*)p, &found, v, false, ORDER, ORDER))       \
      return true;                                                                            \
    __builtin_memcpy(expected, &found, sizeof(found));                                        \
    return false;                                                                             \
  }
  IN_PLACE(COMPARE_EXCHANGE)

  volatile int* lock = lock_of(p);
  mrun_lock(lock);
  bool equal = equal_bytes((const void*)p, expected, size);
  if (equal)
    copy((void*)p, desired, size);
  else
    copy(expected, (const void*)p, size);
  mrun_unlock(lock);
  return equal;
}
#endif
#endif

#else /* the functions with a size */

#if SIZE == 1
typedef uint8_t value;
#elif SIZE == 2
typedef uint16_t value;
#elif SIZE == 4
typedef uint32_t value;
#else
/* uint64_t has only 4 byte alignment on i386 and 32-bit ARM, which makes Clang call a library. */
typedef uint64_t __attribute__((aligned(8))) value;
#endif
/* The caller's `expected` need not have more alignment than its type. */
typedef value __attribute__((aligned(4 < SIZE ? 4 : SIZE))) expected_value;

#define NAME_2(op, size) "___atomic_" #op "_" #size
#define NAME(op, size) NAME_2(op, size)

#if defined(OP_load)
value atomic_load_sized(const volatile value* p, int order) __asm(NAME(load, SIZE));

value atomic_load_sized(const volatile value* p, int order) {
  (void)order;
  return __atomic_load_n(p, ORDER);
}
#elif defined(OP_store)
void atomic_store_sized(volatile value* p, value v, int order) __asm(NAME(store, SIZE));

void atomic_store_sized(volatile value* p, value v, int order) {
  (void)order;
  __atomic_store_n(p, v, ORDER);
}
#elif defined(OP_exchange)
value atomic_exchange_sized(volatile value* p, value v, int order) __asm(NAME(exchange, SIZE));

value atomic_exchange_sized(volatile value* p, value v, int order) {
  (void)order;
  return __atomic_exchange_n(p, v, ORDER);
}
#elif defined(OP_compare_exchange)
bool atomic_compare_exchange_sized(volatile value* p, expected_value* expected, value desired, int success,
                                   int failure) __asm(NAME(compare_exchange, SIZE));

bool atomic_compare_exchange_sized(volatile value* p, expected_value* expected, value desired, int success,
                                   int failure) {
  value found = *expected;

  (void)success;
  (void)failure;
  if (__atomic_compare_exchange_n(p, &found, desired, false, ORDER, ORDER))
    return true;
  *expected = found;
  return false;
}
#else
#if defined(OP_fetch_add)
#define OP fetch_add
#define BUILTIN __atomic_fetch_add
#elif defined(OP_fetch_sub)
#define OP fetch_sub
#define BUILTIN __atomic_fetch_sub
#elif defined(OP_fetch_and)
#define OP fetch_and
#define BUILTIN __atomic_fetch_and
#elif defined(OP_fetch_or)
#define OP fetch_or
#define BUILTIN __atomic_fetch_or
#elif defined(OP_fetch_xor)
#define OP fetch_xor
#define BUILTIN __atomic_fetch_xor
#endif
value atomic_fetch_sized(volatile value* p, value v, int order) __asm(NAME(OP, SIZE));

value atomic_fetch_sized(volatile value* p, value v, int order) {
  (void)order;
  return BUILTIN(p, v, ORDER);
}
#endif
#endif
