/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Small libc for the armv7 test emulator. Own code, no external sources.
   Built with the headers of the iPhoneOS SDK, so that macros and inline
   functions of the SDK (ctype, FILE, jmp_buf) match what is defined here.
   Shared by the files with global functions: tools/split-libc.py puts this text into each unit that it cuts out of
   them, and the files that build.sh compiles directly (string/memcpy.c and its like) include it. */
#include <stdarg.h>
#include <stddef.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
size_t strnlen(const char*, size_t);
#include <ctype.h>
#include <runetype.h>
#include <setjmp.h>
#include <errno.h>
#include <limits.h>
#include <inttypes.h>
#include <unistd.h>
#include <mrun-ptrauth.h>
#include <sys/mman.h>
#include <math.h>
/* iPhoneOS 4.x SDK (armv6): macho-runtime/build.sh sets _DONT_USE_CTYPE_INLINE_, because there
   _EXTERNALIZE_CTYPE_INLINES_ would define the ctype inlines in every unit. */
#ifdef _DONT_USE_CTYPE_INLINE_
int __maskrune(int, unsigned long), __toupper(int), __tolower(int);

static inline int __istype(int c, unsigned long f) {
  return (c & ~0x7f) == 0 ? !!(_DefaultRuneLocale.__runetype[c] & f) : !!__maskrune(c, f);
}

static inline int __isctype(int c, unsigned long f) {
  return c < 0 || c >= 256 ? 0 : !!(_DefaultRuneLocale.__runetype[c] & f);
}
#endif

extern void __armv7run_exit(int) __attribute__((noreturn));
/* The destructors of the thread-local variables of the main thread run first (pthread-stubs.c). */
extern void mrun_tlv_run_dtors(void);
/* Writes out the buffers of all streams (libc/stdio/stdio.c). */
extern void mrun_stdio_exit(void);
extern void __armv7run_abort(void) __attribute__((noreturn));
extern void mrun_abort_signal(void); /* signals.c: a handler of SIGABRT */
extern long mrun_discard(void*, size_t); /* frees the pages: madvise keeps their contents, as on Darwin */

/* Header before each block, 16 bytes on all targets.  size is the usable
   size (a multiple of 16) plus the BLK_* flags; next links free blocks.  */
struct blk {
  size_t size;
  struct blk* next;
} __attribute__((aligned(16)));

/* A free block above HEAP_CARVE: these pointers lie in its first page, which mrun_discard does not get. */
struct big {
  struct blk h;               /* next links the blocks of a class */
  struct big *prev;           /* in the class */
  struct big *older, *newer;  /* in the list of all classes, by the time of free */
};
struct big_list {
  struct big *oldest, *newest;
};

#define BLK_FREE 1
#define BLK_ALIGNED 2 /* mrun_aligned result, next is the real block */
/* A block in use has its address, xor this constant, in next (see blk_use). */
#define BLK_MAGIC ((uintptr_t)0x6d616c6c6f634d4bULL)
#define BLK_PURGED 4  /* free block above HEAP_CARVE whose pages mrun_discard has released */
#define BLK_REQ 8     /* LP64: bits 32 and up of size are the size that malloc_size reports, divided by 16 */
#define BLK_FLAGS 15
#define HEAP_SMALL 1024  /* 16 byte classes up to here */
#define HEAP_CARVE 0x20000 /* classes up to here are cut from chunks */
#define HEAP_BIG 0x40000000 /* power of two classes up to here, then mmap */
#define HEAP_ZERO_ON_FREE 1008 /* free() clears blocks up to here, as macOS 26 does */
#ifdef __LP64__
/* Sizes of Darwin's allocator (measured on macOS 26, x86_64): 16 byte steps up to 1008, 512 byte steps up to
   HEAP_DARWIN_SMALL, then whole pages. The blocks above HEAP_DARWIN_SMALL and up to HEAP_BIG keep power of two
   capacities (for reuse); malloc_size reports the size of a block of Darwin (BLK_REQ). */
#define HEAP_DARWIN_SMALL 32768
#define HEAP_NBINS (HEAP_SMALL / 16 + (HEAP_DARWIN_SMALL / 512 - 2) + 15)
#else
#define HEAP_NBINS (HEAP_SMALL / 16 + 20)
#endif
#define HEAP_CHUNK 0x100000
#ifdef __LP64__
#define HEAP_CHUNK_LARGE 0x400000 /* while the program uses more than HEAP_FEW: the loader aligns it for huge pages */
#else
#define HEAP_CHUNK_LARGE HEAP_CHUNK
#endif
/* Free blocks above HEAP_CARVE (see heap_limit): the bytes that may stay mapped, and the smallest and the largest limit
   for those of them that keep their pages. */
#ifdef __LP64__
#define HEAP_CACHE_MAX 0x100000000
#define HEAP_DIRTY_MAX 0x80000000
#else
#define HEAP_CACHE_MAX 0x10000000
#define HEAP_DIRTY_MAX 0x10000000
#endif
#define HEAP_DIRTY_MIN 0x4000000
#define HEAP_PERIOD 1000000000 /* ns */
#define HEAP_PURGE_ALIGN 0x4000 /* the largest page size of a guest */

/* A cache of free blocks of the classes up to HEAP_CARVE in front of the heap (see cache_try). */
#define HEAP_SHARED 64 /* the caches that threads share */
#ifdef __x86_64__
#define HEAP_OWNED 64 /* more caches: with heap_owned, the threads below this number have one for themselves */
#else
#define HEAP_OWNED 0
#endif
#define HEAP_CACHES (HEAP_OWNED + HEAP_SHARED)
/* The blocks that go between the heap and a cache at once, at most, and their bytes with the headers. While the program
   uses no more than HEAP_FEW bytes, a cache takes HEAP_LESS times fewer blocks that were never used: writing their
   headers takes page faults. */
#define HEAP_BATCH 256
#define HEAP_BATCH_BYTES 0x10000
#define HEAP_LESS 4
#define HEAP_FEW 0x1000000
#define HEAP_KEEP 0x200000 /* bytes that a cache may keep, with the headers */
#ifdef __LP64__
#define HEAP_CACHE_BINS (HEAP_SMALL / 16 + (HEAP_DARWIN_SMALL / 512 - 2) + 2)
#else
#define HEAP_CACHE_BINS (HEAP_SMALL / 16 + 7)
#endif
struct heap_cache {
  volatile int lock;
  int free_in_child; /* set by fork */
  size_t blocks, bytes; /* in use: allocated from this cache less freed into it, so only the sum of all is meaningful */
  size_t counted;       /* the part of bytes that heap_in_caches contains; under heap_lock */
  size_t held;             /* bytes of the blocks in bins, with their headers */
  const struct blk* fresh; /* for calloc: the last block above HEAP_CARVE that heap_alloc gave out, 0 if it was used before */
  struct {
    struct blk* first;
    size_t n;
  } bins[HEAP_CACHE_BINS];
} __attribute__((aligned(128))); /* a cache line of its own, and the one that x86 fetches with it */

#ifdef HEAP_CHECK /* the build for the self tests (heapcheck in build.sh) */
#define HEAP_TEST(...) __VA_ARGS__
extern void (*heap_test_held)(void); /* called while the thread holds a cache */
extern int heap_test_no_memory;      /* mappings of the heap fail */
extern size_t heap_test_blocks;      /* made by the heap and not unmapped */
extern size_t heap_test_lost;        /* of these, neither free nor in use: malloc_zone_statistics counts them */
extern size_t heap_test_locked;      /* the free blocks in caches that are locked, counted at the same time */
extern void (*heap_test_closed)(void); /* called by fork while no thread may take a cache */
extern int heap_test_forked;         /* a child of fork may have lost blocks, otherwise a change of the number aborts */
#else
#define HEAP_TEST(...)
#endif

struct sink {
  char* buf;        /* NULL: write to fp, or count only if fp is NULL */
  size_t size, pos; /* buffer capacity and characters wanted so far */
  FILE* fp;
  char tmp[256];
  int ntmp;
};

/* For the string functions of ARMv6, which has no vectors and handles a word of the size of a register at a time. All
   targets are little endian: the first byte in memory is the lowest one. */
typedef uintptr_t __attribute__((may_alias)) word;
#define WORD_ONES (~(word)0 / 255)
#define WORD_HIGH (WORD_ONES << 7)
/* Not 0 if W has a zero byte. Then the lowest bit set is the high bit of the first zero byte. */
#define WORD_ZERO(w) (((w)-WORD_ONES) & ~(w)&WORD_HIGH)
#define WORD_FIRST(bits) ((size_t)(sizeof(word) == 8 ? __builtin_ctzll(bits) : __builtin_ctz((unsigned)(bits))) / 8)
#define WORD_ALIGNED(p) (!((uintptr_t)(p) & (sizeof(word) - 1)))
/* A word at P does not reach into the next page, which may not be mapped. */
#define WORD_IN_PAGE(p) (((uintptr_t)(p)&0xfff) <= 0x1000 - sizeof(word))
__attribute__((unused)) static inline word word_at(const void* p) {
  struct {
    word w;
  } __attribute__((packed, may_alias)) const* u = p;

  return u->w;
}

#define MAXATEXIT 1024
extern struct blk *heap_bins[HEAP_NBINS], *heap_tails[HEAP_NBINS]; /* tails: the last block of a bin above HEAP_CARVE */
/* Lists of free blocks of a class up to HEAP_CARVE, which the caches take and give back as a whole (see list_next). */
extern struct blk* heap_lists[HEAP_CACHE_BINS];
extern struct big_list heap_ages[2]; /* the free blocks above HEAP_CARVE: with pages, and without (BLK_PURGED) */
extern char *heap_cur, *heap_end;
extern struct heap_cache heap_caches[HEAP_CACHES];
#ifdef __x86_64__
extern int heap_owned; /* 0, or each thread has the address of its own cache at %gs:-16 (0 if it has none), and the
                          threads with caches had numbers below this one */
extern volatile int heap_closed; /* fork: no thread may lock its own cache */
#endif
/* For malloc_zone_statistics: the blocks in use that did not come from a cache, and the largest sum with the caches. */
extern size_t heap_blocks, heap_in_use, heap_in_use_max;
extern size_t heap_in_caches; /* the bytes of the caches when each was at the heap last */
extern uintptr_t heap_lo, heap_hi; /* span of the memory of the heap */
extern size_t heap_cached, heap_dirty; /* bytes of free blocks above HEAP_CARVE, and of those with pages */
extern size_t heap_large, heap_peak[2]; /* bytes of blocks above HEAP_CARVE in use, the maximum in this period and the one before */
extern unsigned long long heap_period; /* its start */
extern void (*atexit_fn[MAXATEXIT])(void);
extern int atexit_n;
extern char** environ;
/* The strings that setenv allocated and the array that setenv or putenv allocated last. */
extern char** env_owned;
extern size_t env_owned_count, env_owned_room;
extern char** env_array;
size_t mrun_heap_size(const void* p);
void mrun_heap_fork(void); /* libc/process/fork.c */
void mrun_heap_after_fork(int child);
extern unsigned long mrun_tself(void);
int isalnum(int), isalpha(int), isblank(int), iscntrl(int), isdigit(int), isgraph(int),
    islower(int);
int isprint(int), ispunct(int), isspace(int), isupper(int), isxdigit(int), toupper(int),
    tolower(int);
extern int the_errno;
/* The locks of the C library (mrun_lock): the heap, the atexit list and the environment. The streams of stdio
   have a lock of their own (libc/stdio/stdio.c). */
extern volatile int heap_lock, atexit_lock, env_lock;
