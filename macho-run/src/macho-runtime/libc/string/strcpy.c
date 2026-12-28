/* strcpy. */
#include "../libc-shared.h"
#include "copy.h"

char* strcpy(char* d, const char* s) {
  return copy_all(d, s, 0);
}
