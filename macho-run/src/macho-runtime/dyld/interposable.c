/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Functions that interposing (__DATA,__interpose of a dylib) replaces also for the calls inside the C library.
   On Darwin they are in other dylibs than their callers in libsystem_c.dylib, which calls them through its binds:
   memory that strdup, getline or realpath allocate comes from the replacement, and the program can give it to the
   replacement's free. The C library of the emulator is one image without binds. build.sh renames the definition
   of each NAME below to mrun_real_NAME (only in the libsystem image, not in libc.a), and NAME calls through the
   pointer mrun_interpose_NAME, which the loader sets to the replacement (src/loader/macho/loader.cpp). Without an
   entry here, an interposed function is only replaced for the calls of the other images.

   An entry only takes effect if build.sh finds the definition in libc.a: MRUN_HAS_NAME. Not compiled with
   mrunlibc.h: a thread may be preempted in these functions, as in the replacement they call. */
#include <stddef.h>

#define INTERPOSABLE(ret, name, params, args)                                                        \
  extern ret mrun_real_##name params;                                                                \
  ret(*mrun_interpose_##name) params = mrun_real_##name;                                             \
  ret name params {                                                                                  \
    return mrun_interpose_##name args;                                                               \
  }

#define INTERPOSABLE_VOID(name, params, args)                                                        \
  extern void mrun_real_##name params;                                                               \
  void(*mrun_interpose_##name) params = mrun_real_##name;                                            \
  void name params {                                                                                 \
    mrun_interpose_##name args;                                                                      \
  }

#ifdef MRUN_HAS_malloc
INTERPOSABLE(void*, malloc, (size_t n), (n))
#endif
#ifdef MRUN_HAS_calloc
INTERPOSABLE(void*, calloc, (size_t n, size_t size), (n, size))
#endif
#ifdef MRUN_HAS_realloc
INTERPOSABLE(void*, realloc, (void* p, size_t n), (p, n))
#endif
#ifdef MRUN_HAS_reallocf
INTERPOSABLE(void*, reallocf, (void* p, size_t n), (p, n))
#endif
#ifdef MRUN_HAS_valloc
INTERPOSABLE(void*, valloc, (size_t n), (n))
#endif
#ifdef MRUN_HAS_posix_memalign
INTERPOSABLE(int, posix_memalign, (void** p, size_t align, size_t n), (p, align, n))
#endif
#ifdef MRUN_HAS_aligned_alloc
INTERPOSABLE(void*, aligned_alloc, (size_t align, size_t n), (align, n))
#endif
#ifdef MRUN_HAS_malloc_size
INTERPOSABLE(size_t, malloc_size, (const void* p), (p))
#endif
#ifdef MRUN_HAS_malloc_good_size
INTERPOSABLE(size_t, malloc_good_size, (size_t n), (n))
#endif
#ifdef MRUN_HAS_free
INTERPOSABLE_VOID(free, (void* p), (p))
#endif
#ifdef MRUN_HAS_malloc_default_zone
INTERPOSABLE(void*, malloc_default_zone, (void), ())
#endif
/* _exit is in libsystem_kernel.dylib: exit, _Exit, quick_exit and daemon end the program with it. LeakSanitizer
   replaces it to change the exit status of a program with leaks. It is a single call through the pointer, so it
   stays async-signal-safe for the child of fork and vfork. */
#ifdef MRUN_HAS__exit
INTERPOSABLE_VOID(_exit, (int status), (status))
#endif
/* The functions that the checked variants in libc/string/string-chk.c call, and that an AddressSanitizer runtime replaces. */
#ifdef MRUN_HAS_memcpy
INTERPOSABLE(void*, memcpy, (void* d, const void* s, size_t n), (d, s, n))
#endif
#ifdef MRUN_HAS_memmove
INTERPOSABLE(void*, memmove, (void* d, const void* s, size_t n), (d, s, n))
#endif
#ifdef MRUN_HAS_memset
INTERPOSABLE(void*, memset, (void* d, int c, size_t n), (d, c, n))
#endif
#ifdef MRUN_HAS_strcpy
INTERPOSABLE(char*, strcpy, (char* d, const char* s), (d, s))
#endif
#ifdef MRUN_HAS_strncpy
INTERPOSABLE(char*, strncpy, (char* d, const char* s, size_t n), (d, s, n))
#endif
#ifdef MRUN_HAS_strcat
INTERPOSABLE(char*, strcat, (char* d, const char* s), (d, s))
#endif
#ifdef MRUN_HAS_strncat
INTERPOSABLE(char*, strncat, (char* d, const char* s, size_t n), (d, s, n))
#endif
