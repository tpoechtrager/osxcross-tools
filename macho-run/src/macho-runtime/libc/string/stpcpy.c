/* stpcpy. */
#include "../libc-shared.h"
#include "copy.h"

char* stpcpy(char* d, const char* s) {
  return d + copy_string(d, s, SIZE_MAX);
}
