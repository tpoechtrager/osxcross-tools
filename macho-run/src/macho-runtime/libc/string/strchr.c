/* strchr. */
#include "../libc-shared.h"
#include "find-char.h"

char* strchr(const char* s, int c) {
  return (char*)find_char((const byte*)s, (byte)c, 0);
}
