/* strlen. */
#include "../libc-shared.h"
#include "length.h"

size_t strlen(const char* s) {
  return string_length((const byte*)s);
}
