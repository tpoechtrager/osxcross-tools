/* libatomicinterpose.dylib for atomic-interpose.c: a memcpy that loads a large atomic itself when it copies as many
   bytes as that has. */
#include <stddef.h>
#include <string.h>

void load_any(size_t, const volatile void*, void*, int) __asm("___atomic_load");

static const volatile void* target;
static size_t target_size;
static int inside, calls;

static void* my_memcpy(void* d, const void* s, size_t n) {
  if (n == target_size && !inside) {
    unsigned char now[256];

    inside = 1;
    load_any(n, target, now, __ATOMIC_SEQ_CST);
    inside = 0;
    calls++;
  }
  return memcpy(d, s, n);
}

/* Arms the replacement for the atomic TARGET of SIZE bytes, at most 256; returns the calls so far. */
int lib_watch(const volatile void* t, size_t size) {
  target = t;
  target_size = size;
  return calls;
}

__attribute__((used)) static struct {
  const void* replacement;
  const void* replacee;
} interpose[] __attribute__((section("__DATA,__interpose"))) = {{(const void*)my_memcpy, (const void*)memcpy}};
