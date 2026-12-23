/* strcpy. */
#include "../libc-shared.h"
#include "copy.h"

char* strcpy(char* d, const char* s) {
  copy_string(d, s, SIZE_MAX);
  return d;
}
