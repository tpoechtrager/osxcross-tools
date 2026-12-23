/* memcpy copies like memmove: macOS copies overlapping areas correctly. */
#include "../libc-shared.h"
#include "jump.h"

DEFINE_JUMP(memcpy)
