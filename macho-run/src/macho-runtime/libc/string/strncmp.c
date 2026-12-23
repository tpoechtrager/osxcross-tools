/* strncmp. */
#include "../libc-shared.h"
#include "string-compare.h"

int strncmp(const char* a, const char* b, size_t n) {
  return string_diff((const byte*)a, (const byte*)b, n);
}
