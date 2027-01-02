/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* memcpy copies like memmove: macOS copies overlapping areas correctly. */
#include "../libc-shared.h"
#include "jump.h"

DEFINE_JUMP(memcpy)
