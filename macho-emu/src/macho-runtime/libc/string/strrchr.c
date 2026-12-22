/* strrchr. */
#include "../libc-shared.h"
#include "find-char.h"

char* strrchr(const char* s, int c) {
  return (char*)find_char((const byte*)s, (byte)c, 1);
}
