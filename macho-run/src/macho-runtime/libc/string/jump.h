/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* memmove and memcpy are jumps to mrun_memmove, each with a file of its own. A program may define either of them, also
   in terms of the other one: the one of libc.a never calls back into the program. */
#ifndef MRUN_STRING_JUMP_H
#define MRUN_STRING_JUMP_H

#include <stddef.h>

void* mrun_memmove(void* d, const void* s, size_t n); /* mrun_memmove.c */

#if defined(__arm__) && __ARM_ARCH < 7
/* Clang has no guaranteed tail call for ARMv6. Branch in ARM state, so that ld64 can switch to a Thumb target. */
#define DEFINE_JUMP(name)                                                                          \
  __attribute__((naked, target("arm"))) void* name(void* d, const void* s, size_t n) {             \
    __asm__("b _mrun_memmove");                                                                    \
  }
#else
#define DEFINE_JUMP(name)                                 \
  void* name(void* d, const void* s, size_t n) {          \
    __attribute__((musttail)) return mrun_memmove(d, s, n); \
  }
#endif

#endif
