/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Program start, errno, failed checks and the cache flushing calls.
   tools/split-libc.py cuts one unit per global function out of this file. */
#include "../libc-shared.h"

/* The loader binds every import at load time: a call of dyld's lazy binder is a bug. */
void dyld_stub_binder(void) {
  static const char m[] = "dyld_stub_binder called: the loader binds all imports at load time\n";
  write(2, m, sizeof m - 1);
  abort();
}

extern void mrun_set_progname(const char*);

extern void mrun_set_args(int, char**);

int* __error(void) {
  extern int* mrun_errno_ptr(void);
  return mrun_errno_ptr();
}

void __assert_rtn(const char* fn, const char* file, int line, const char* expr) {
  fprintf(stderr, "Assertion failed: (%s), function %s, file %s, line %d.\n", expr, fn, file, line);
  abort();
}

void __stack_chk_fail(void) {
  fputs("stack smashing detected\n", stderr);
  abort();
}

extern void mrun_icache(void*, size_t);

/* The loader flushes the instruction cache of the host (--native on ARM). */
void __clear_cache(void* b, void* e) {
  mrun_icache(b, (size_t)((char*)e - (char*)b));
}

void sys_icache_invalidate(void* p, size_t n) {
  mrun_icache(p, n);
}

void sys_dcache_flush(void* p, size_t n) {
  (void)p;
  (void)n;
}

/* Returns the apple strings, main's fourth argument. The start code must not look for them after the initializers: unsetenv
   moves the entries of envp. */
char** __libc_init(void* sp) {
  uintptr_t* w = sp;
  int argc = w[0];
  char** apple;

  environ = (char**)(w + 1 + argc + 1);
  apple = environ;

  while (*apple++)
    ;

  if (argc > 0) {
    static const char key[] = "executable_path="; /* the first apple string */

    /* On macOS the name is that of the file. argv[0] can be anything, such as "-sh". */
    mrun_set_progname(*apple && !strncmp(*apple, key, sizeof key - 1) ? *apple + sizeof key - 1 : ((char**)(w + 1))[0]);
  }

  mrun_set_args(argc, (char**)(w + 1));
  init_ctype();
#if defined(__i386__) || defined(__x86_64__) || defined(__arm64__)
  extern void mrun_tsd_main(void);
  mrun_tsd_main();
#endif
#ifdef __x86_64__
  extern void mrun_direct_init(void);
  mrun_direct_init();
#endif
  return apple;
}
