/* memset. */
#include "../libc-shared.h"
#include "set.h"

void* memset(void* d, int c, size_t n) {
  fill_bytes(d, (byte)c, n);
  return d;
}
