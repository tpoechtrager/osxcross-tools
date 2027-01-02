/* Copyright (C) 2027 Thomas Poechtrager. SPDX-License-Identifier: MIT */

/* The __atomic_* functions of Apple's libSystem, which compilers call for the atomics that they do not expand in place
   (https://gcc.gnu.org/wiki/Atomic/GCCMM/LIbrary). iOS 4.2 has none, so armv6 does not use this file.

   build.sh compiles it once for every function, with -DOP_<operation> and -DSIZE=<bytes>: a program that defines one of
   them itself must not get a second one from libc.a. The functions with a size never take a lock: programs also expand
   the atomics in place on the same variable, and use them in memory that processes share. So each must expand in place
   here too, or it would call itself. Every memory order is done as sequentially consistent. */
#include <stdbool.h>
#include <stdint.h>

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
#define ORDER __ATOMIC_SEQ_CST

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
