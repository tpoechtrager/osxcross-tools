/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Network interfaces: the emulator has none of them. The functions fail
   the way a system without the feature does, so that a program that tests for the feature takes its other
   path (no abort). The errno values are those of Darwin, from the SDK headers. */
#include <errno.h>

