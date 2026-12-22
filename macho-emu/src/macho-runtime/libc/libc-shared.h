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
extern void emu_tlv_run_dtors(void);
/* Writes out the buffers of all streams (libc/stdio/stdio.c). */
extern void emu_stdio_exit(void);
/* Threads started by pthread_create that have not ended (pthread-stubs.c). */
extern volatile unsigned emu_threads;
extern void __armv7run_abort(void) __attribute__((noreturn));
extern void emu_abort_signal(void); /* signals.c: a handler of SIGABRT */
extern long emu_discard(void*, size_t); /* frees the pages: madvise keeps their contents, as on Darwin */

/* Header before each block, 16 bytes on all targets.  size is the usable
   size (a multiple of 16) plus the BLK_* flags; next links free blocks.  */
struct blk {
  size_t size;
  struct blk* next;
} __attribute__((aligned(16)));

#define BLK_FREE 1
#define BLK_ALIGNED 2 /* emu_aligned result, next is the real block */
/* A block in use has its address, xor this constant, in next (see heap_mark). */
#define BLK_MAGIC ((uintptr_t)0x6d616c6c6f634d4bULL)
#define BLK_PURGED 4  /* free block above HEAP_CARVE whose pages emu_discard has released */
#define BLK_REQ 8     /* LP64: bits 32 and up of size are the size that malloc_size reports, divided by 16 */
#define BLK_FLAGS 15
#define HEAP_SMALL 1024  /* 16 byte classes up to here */
#define HEAP_CARVE 0x20000 /* classes up to here are cut from chunks */
#define HEAP_BIG 0x40000000 /* power of two classes up to here, then mmap */
#define HEAP_ZERO_ON_FREE 1008 /* free() clears blocks up to here, as macOS 26 does */
#ifdef __LP64__
/* Sizes of Darwin's allocator (measured on macOS 26, x86_64): 16 byte steps up to 1008, 512 byte steps up to
   HEAP_DARWIN_SMALL, then whole pages. The blocks above HEAP_DARWIN_SMALL keep power of two capacities (for reuse);
   malloc_size reports the size of a block of Darwin (BLK_REQ). */
#define HEAP_DARWIN_SMALL 32768
#define HEAP_NBINS (HEAP_SMALL / 16 + (HEAP_DARWIN_SMALL / 512 - 2) + 15)
#else
#define HEAP_NBINS (HEAP_SMALL / 16 + 20)
#endif
#define HEAP_CHUNK 0x100000
#define HEAP_CACHE_MAX 0x40000000 /* free bytes that blocks above HEAP_CARVE may keep mapped */
#ifndef HEAP_DIRTY_MAX
#define HEAP_DIRTY_MAX 0x4000000 /* of these, bytes that may keep their pages */
#endif
#ifndef HEAP_DIRTY_THREAD
#define HEAP_DIRTY_THREAD 0x2000000 /* and further bytes per thread of pthread_create that ran at the same time */
#endif
#define HEAP_PURGE_ALIGN 0x4000 /* the largest page size of a guest */

struct sink {
  char* buf;        /* NULL: write to fp, or count only if fp is NULL */
  size_t size, pos; /* buffer capacity and characters wanted so far */
  FILE* fp;
  char tmp[256];
  int ntmp;
};

/* The string functions compare a word of the size of a register at a time. All targets are little endian: the first
   byte in memory is the lowest one. */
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

#define MAXATEXIT 64
extern struct blk *heap_bins[HEAP_NBINS], *heap_tails[HEAP_NBINS]; /* tails: the last block of a bin above HEAP_CARVE */
extern char *heap_cur, *heap_end;
extern size_t heap_in_use, heap_in_use_max;  /* of the blocks in use, for malloc_zone_statistics */
extern unsigned heap_blocks;
extern uintptr_t heap_lo, heap_hi; /* span of the memory of the heap */
extern unsigned heap_threads;
extern size_t heap_cached, heap_dirty; /* bytes of free blocks above HEAP_CARVE, and of those with pages */
extern void (*atexit_fn[MAXATEXIT])(void);
extern int atexit_n;
extern char** environ;
/* The strings that setenv allocated and the array that setenv or putenv allocated last. */
extern char** env_owned;
extern size_t env_owned_count, env_owned_room;
extern char** env_array;
size_t emu_heap_size(const void* p);
int isalnum(int), isalpha(int), isblank(int), iscntrl(int), isdigit(int), isgraph(int),
    islower(int);
int isprint(int), ispunct(int), isspace(int), isupper(int), isxdigit(int), toupper(int),
    tolower(int);
extern int the_errno;
/* The locks of the C library (emu_lock): the heap, the atexit list and the environment. The streams of stdio
   have a lock of their own (libc/stdio/stdio.c). */
extern volatile int heap_lock, atexit_lock, env_lock;
