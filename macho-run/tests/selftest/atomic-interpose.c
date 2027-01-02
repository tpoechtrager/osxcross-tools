// The __atomic_* functions for any size call no memcpy under their lock: an interposed memcpy
// (atomic-interpose-lib.c) that uses the same atomic would wait for that lock forever. It does on macOS 27.
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

int lib_watch(const volatile void*, size_t);
void load_any(size_t, const volatile void*, void*, int) __asm("___atomic_load");
void store_any(size_t, volatile void*, const void*, int) __asm("___atomic_store");
void exchange_any(size_t, volatile void*, const void*, void*, int) __asm("___atomic_exchange");
bool cas_any(size_t, volatile void*, void*, const void*, int, int) __asm("___atomic_compare_exchange");

enum { SIZE = 200 };
static unsigned char object[SIZE], a[SIZE], b[SIZE];

int main(void) {
  void* (*volatile copy)(void*, const void*, size_t) = memcpy; // not expanded in place
  bool ok;

  memset(a, 1, SIZE);
  lib_watch(object, SIZE);
  copy(b, a, SIZE);
  ok = lib_watch(object, SIZE) == 1; // the replacement is in place
  store_any(SIZE, object, a, 5);
  load_any(SIZE, object, b, 5);
  exchange_any(SIZE, object, a, b, 5);
  ok = cas_any(SIZE, object, b, a, 5, 5) && ok;
  b[0] = 2;
  ok = !cas_any(SIZE, object, b, a, 5, 5) && ok;
  ok = lib_watch(object, SIZE) == 1 && ok && b[0] == 1;
  puts(ok ? "atomic-interpose: ok" : "atomic-interpose: FAIL");
  return !ok;
}
