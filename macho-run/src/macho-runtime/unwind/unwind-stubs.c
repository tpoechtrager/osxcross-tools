/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* What libunwind and the personality routine need from the system, for one thread and one image. */
#include <stddef.h>
#include <stdlib.h>

/* pthread_rwlock_rdlock, _wrlock and _unlock are in dylib-libc.c, _dyld_register_func_for_remove_image in
   dyld-images.c. */

void __compilerrt_abort_impl(const char* file, int line, const char* func) {
  (void)file;
  (void)line;
  (void)func;
  abort();
}
