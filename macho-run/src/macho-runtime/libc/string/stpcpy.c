/* stpcpy. */
#include "../libc-shared.h"
#include "copy.h"

char* stpcpy(char* d, const char* s) {
  return copy_all(d, s, 1);
}
