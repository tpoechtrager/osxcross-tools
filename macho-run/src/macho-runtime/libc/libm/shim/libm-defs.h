/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Included into every file of musl/ (-include). */
#define hidden __attribute__((visibility("hidden")))
/* Mach-O has no symbol aliases. The names that Darwin does not have are dropped (pow10, drem, dremf); darwin.c
   defines lgamma_r and the other functions that Darwin has under both names. */
#define weak_alias(old, new) extern char libm_no_alias_##new
/* The sign of lgamma is in Darwin's signgam. */
#define __signgam signgam
