
//@@shared
/* Small libc for the armv7 test emulator. Own code, no external sources.
   Built with the headers of the iPhoneOS SDK, so that macros and inline
   functions of the SDK (ctype, FILE, jmp_buf) match what is defined here. */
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

//@@code
/* ---- string.h ---- */

void* memcpy(void* d, const void* s, size_t n) {
  unsigned char* a = d;
  const unsigned char* b = s;

  while (n--)
    *a++ = *b++;
  return d;
}

void* memmove(void* d, const void* s, size_t n) {
  unsigned char* a = d;
  const unsigned char* b = s;

  if (a < b)
    while (n--)
      *a++ = *b++;
  else
    while (n--)
      a[n] = b[n];

  return d;
}

void* memset(void* d, int c, size_t n) {
  unsigned char* a = d;

  while (n--)
    *a++ = (unsigned char)c;
  return d;
}

int memcmp(const void* x, const void* y, size_t n) {
  const unsigned char *a = x, *b = y;

  for (; n >= sizeof(word); n -= sizeof(word), a += sizeof(word), b += sizeof(word)) {
    word d = word_at(a) ^ word_at(b);

    if (d) {
      size_t i = WORD_FIRST(d);
      return a[i] - b[i];
    }
  }

  for (; n; n--, a++, b++)
    if (*a != *b)
      return *a - *b;

  return 0;
}

void* memchr(const void* s, int c, size_t n) {
  const unsigned char* p = s;
  const word k = WORD_ONES * (unsigned char)c;

  for (; n && !WORD_ALIGNED(p); n--, p++)
    if (*p == (unsigned char)c)
      return (void*)p;
  for (; n >= sizeof(word); n -= sizeof(word), p += sizeof(word)) {
    word w = *(const word*)p ^ k, z = WORD_ZERO(w);

    if (z)
      return (void*)(p + WORD_FIRST(z));
  }
  for (; n; n--, p++)
    if (*p == (unsigned char)c)
      return (void*)p;

  return 0;
}

size_t strlen(const char* s) {
  const char* p = s;
  word z;

  for (; !WORD_ALIGNED(p); p++)
    if (!*p)
      return p - s;
  while (!(z = WORD_ZERO(*(const word*)p)))
    p += sizeof(word);
  return p - s + WORD_FIRST(z);
}

size_t strnlen(const char* s, size_t m) {
  const char* e = memchr(s, 0, m);

  return e ? (size_t)(e - s) : m;
}

char* strcpy(char* d, const char* s) {
  char* r = d;

  while ((*d++ = *s++))
    ;
  return r;
}

char* strncpy(char* d, const char* s, size_t n) {
  size_t i = 0;

  for (; i < n && s[i]; i++)
    d[i] = s[i];
  for (; i < n; i++)
    d[i] = 0;

  return d;
}

char* strcat(char* d, const char* s) {
  strcpy(d + strlen(d), s);
  return d;
}

char* strncat(char* d, const char* s, size_t n) {
  char* e = d + strlen(d);

  while (n-- && *s)
    *e++ = *s++;
  *e = 0;
  return d;
}

int strcmp(const char* a, const char* b) {
  while (WORD_IN_PAGE(a) && WORD_IN_PAGE(b)) {
    word w = word_at(a);

    if (w != word_at(b) || WORD_ZERO(w))
      break;
    a += sizeof(word), b += sizeof(word);
  }
  while (*a && *a == *b)
    a++, b++;

  /* The difference of the bytes, as on macOS 26 (Clang folds calls with constant arguments to -1, 0 or 1). */
  return *(const unsigned char*)a - *(const unsigned char*)b;
}

int strncmp(const char* a, const char* b, size_t n) {
  for (; n >= sizeof(word) && WORD_IN_PAGE(a) && WORD_IN_PAGE(b); n -= sizeof(word)) {
    word w = word_at(a);

    if (w != word_at(b) || WORD_ZERO(w))
      break;
    a += sizeof(word), b += sizeof(word);
  }
  for (; n; n--, a++, b++) {
    if (*a != *b)
      return *(const unsigned char*)a - *(const unsigned char*)b;
    if (!*a)
      break;
  }

  return 0;
}

char* strchr(const char* s, int c) {
  const word k = WORD_ONES * (unsigned char)c;

  for (; !WORD_ALIGNED(s); s++) {
    if (*s == (char)c)
      return (char*)s;
    if (!*s)
      return 0;
  }
  for (;; s += sizeof(word)) {
    word w = *(const word*)s, x = w ^ k;

    if (WORD_ZERO(w) | WORD_ZERO(x))
      break;
  }
  for (;; s++) {
    if (*s == (char)c)
      return (char*)s;
    if (!*s)
      return 0;
  }
}

char* strrchr(const char* s, int c) {
  const char* r = 0;

  for (;; s++) {
    if (*s == (char)c)
      r = s;
    if (!*s)
      return (char*)r;
  }
}

char* strstr(const char* h, const char* n) {
  size_t l = strlen(n);

  if (!l)
    return (char*)h;
  for (; *h; h++)
    if (*h == *n && !strncmp(h, n, l))
      return (char*)h;

  return 0;
}

size_t strspn(const char* s, const char* a) {
  size_t n = 0;

  while (s[n] && strchr(a, s[n]))
    n++;
  return n;
}

size_t strcspn(const char* s, const char* r) {
  size_t n = 0;

  while (s[n] && !strchr(r, s[n]))
    n++;
  return n;
}

char* strpbrk(const char* s, const char* a) {
  s += strcspn(s, a);
  return *s ? (char*)s : 0;
}

int strcasecmp(const char* a, const char* b) {
  while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b))
    a++, b++;

  return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

void bzero(void* p, size_t n) {
  memset(p, 0, n);
}

/* Clang for macOS calls __bzero for memset (p, 0, n). */
void __bzero(void* p, size_t n) {
  memset(p, 0, n);
}

void bcopy(const void* s, void* d, size_t n) {
  memmove(d, s, n);
}

/* ---- malloc ---- */

/* Size classes with one free list each, no coalescing.  Small blocks are
   cut from 1 MiB chunks.  Blocks above HEAP_CARVE get their own mmap and stay
   mapped on their free list for reuse (up to HEAP_CACHE_MAX bytes): a fresh
   mapping costs a page fault per page and a memfd in the loader.  Free blocks
   keep their pages up to HEAP_DIRTY_MAX bytes in total, plus HEAP_DIRTY_THREAD
   per thread; further ones give them back with emu_discard (BLK_PURGED) and
   stay mapped.  The largest number of threads that free has seen counts
   (heap_threads): a program that starts one group of threads after another
   needs the pages again.  Blocks above HEAP_BIG are mapped and unmapped for
   each call.  heap_lock protects the lists and the counters.  */

/* heap_lo and heap_hi span the memory of the heap: emu_heap_size recognizes a pointer that malloc did not return and
   reports 0 for it, as Apple's malloc_size does. */
static void heap_mark(struct blk* b) {
  b->next = (struct blk*)((uintptr_t)b ^ BLK_MAGIC);
  if ((uintptr_t)b < heap_lo || !heap_lo)
    heap_lo = (uintptr_t)b;
  if ((uintptr_t)b + sizeof *b + b->size > heap_hi)
    heap_hi = (uintptr_t)b + sizeof *b + b->size;
}

/* The capacity of a block, and the size that malloc_size reports for it. */
static size_t blk_cap(const struct blk* b) {
  size_t s = b->size;

#ifdef __LP64__
  if (s & BLK_REQ)
    s &= 0xffffffffu;
#endif
  return s & ~(size_t)BLK_FLAGS;
}

static size_t blk_usable(const struct blk* b) {
#ifdef __LP64__
  if (b->size & BLK_REQ)
    return (b->size >> 32) << 4;
#endif
  return blk_cap(b);
}

/* A block of capacity sz above HEAP_DARWIN_SMALL gets the size of a request of n bytes on Darwin: whole pages. */
static void heap_request(struct blk* b, size_t n) {
#ifdef __LP64__
  size_t sz = b->size;

  if (sz > HEAP_DARWIN_SMALL && sz <= HEAP_BIG) {
    size_t page = (size_t)getpagesize(), d = (n + page - 1) & ~(page - 1);

    b->size = sz | BLK_REQ | ((d >> 4) << 32);
  }
#else
  (void)b;
  (void)n;
#endif
}

/* What malloc_zone_statistics reports: the usable size of the blocks in use. */
static void heap_account(size_t size) {
  heap_blocks++;
  heap_in_use += size;
  if (heap_in_use > heap_in_use_max)
    heap_in_use_max = heap_in_use;
}

/* Bin index for usable size n; *sz gets the class size.  */
static int heap_bin(size_t n, size_t* sz) {
#ifdef __LP64__
  size_t c = 0x10000; /* the capacity of the blocks above HEAP_DARWIN_SMALL: 2^16 and up */
  int i = HEAP_SMALL / 16 + (HEAP_DARWIN_SMALL / 512 - 2);

  if (n <= HEAP_SMALL) {
    *sz = n ? (n + 15) & ~(size_t)15 : 16;
    return *sz / 16 - 1;
  }
  if (n <= HEAP_DARWIN_SMALL) {
    *sz = (n + 511) & ~(size_t)511;
    return HEAP_SMALL / 16 + (int)(*sz / 512) - 3;
  }
#else
  size_t c = 2 * HEAP_SMALL;
  int i = HEAP_SMALL / 16;

  if (n <= HEAP_SMALL) {
    *sz = n ? (n + 15) & ~(size_t)15 : 16;
    return *sz / 16 - 1;
  }
#endif
  while (c < n)
    c *= 2, i++;
  *sz = c;
  return i;
}

static void* heap_alloc(size_t n) {
  struct blk* b;
  size_t sz;
  int i;

  if (n > HEAP_BIG) {
    if (n > (size_t)-1 / 2)
      return 0;
    sz = (n + sizeof *b + 0xfff) & ~(size_t)0xfff;
    b = mmap(0, sz, 3, 0x1002, -1, 0);

    if ((intptr_t)b == -1 || !b)
      return 0;
    b->size = sz - sizeof *b;
    heap_mark(b);
    heap_account(b->size);
    return b + 1;
  }

  i = heap_bin(n, &sz);
  if ((b = heap_bins[i])) {
    heap_bins[i] = b->next;
    if (sz > HEAP_CARVE) {
      if (!b->next)
        heap_tails[i] = 0;
      heap_cached -= sz;
      if (!(b->size & BLK_PURGED))
        heap_dirty -= sz;
    }
    b->size = sz;
    heap_mark(b);
    heap_account(sz);
    heap_request(b, n);
    return b + 1;
  }

  if (sz > HEAP_CARVE) {
    b = mmap(0, sz + sizeof *b, 3, 0x1002, -1, 0);

    if ((intptr_t)b == -1 || !b)
      return 0;
    b->size = sz;
    heap_mark(b);
    heap_account(sz);
    heap_request(b, n);
    return b + 1;
  }

  if ((size_t)(heap_end - heap_cur) < sz + sizeof *b) {
    char* c = mmap(0, HEAP_CHUNK, 3, 0x1002, -1, 0);

    if ((intptr_t)c == -1 || !c)
      return 0;
    heap_cur = c;
    heap_end = c + HEAP_CHUNK;
  }

  b = (struct blk*)heap_cur;
  heap_cur += sz + sizeof *b;
  b->size = sz;
  heap_mark(b);
  heap_account(sz);
  heap_request(b, n);
  return b + 1;
}

void* malloc(size_t n) {
  emu_lock(&heap_lock);
  void* p = heap_alloc(n);
  emu_unlock(&heap_lock);
  if (!p)
    errno = ENOMEM;
  return p;
}

/* A second header before the aligned address points to the real block.  */
void* emu_aligned(size_t align, size_t size) {
  if (!align || (align & (align - 1)))
    return NULL;
  if (align <= 16)
    return malloc(size);
  if (size > SIZE_MAX - align)
    return NULL;
  char* p = malloc(size + align);

  if (!p || !((uintptr_t)p & (align - 1)))
    return p;
  struct blk* b = (struct blk*)p - 1;
  char* q = (char*)(((uintptr_t)p + align - 1) & -align);
  struct blk* r = (struct blk*)q - 1;
  r->size = (blk_cap(b) - (q - p)) | BLK_ALIGNED;
  r->next = b;
  return q;
}

void free(void* p) {
  struct blk* b;
  size_t sz, c;

  if (!p)
    return;
  b = (struct blk*)p - 1;

  if (b->size & BLK_ALIGNED)
    b = b->next;
  if (b->size & BLK_FREE)
    abort(); /* double free */
  sz = blk_cap(b);
  /* macOS clears small blocks on free, and programs that read freed memory rely on it without knowing. From p, not
     from the block: the header of an aligned block must stay. */
  if (sz <= HEAP_ZERO_ON_FREE)
    memset(p, 0, (char*)(b + 1) + sz - (char*)p);
  emu_lock(&heap_lock);
  b->size |= BLK_FREE;
  heap_blocks--;
  heap_in_use -= sz;

  if (sz > HEAP_BIG || (sz > HEAP_CARVE && heap_cached + sz > HEAP_CACHE_MAX)) {
    emu_unlock(&heap_lock);
    munmap(b, sz + sizeof *b);
    return;
  }

  if (sz > HEAP_CARVE) {
    unsigned threads = emu_threads;

    if (heap_threads < threads)
      heap_threads = threads;
    heap_cached += sz;
    if (heap_dirty + sz > HEAP_DIRTY_MAX + (size_t)heap_threads * HEAP_DIRTY_THREAD) {
      /* The pages from the first boundary after the header to the last one before the end. */
      uintptr_t lo = ((uintptr_t)b + sizeof *b + HEAP_PURGE_ALIGN - 1) & ~(uintptr_t)(HEAP_PURGE_ALIGN - 1);
      uintptr_t hi = ((uintptr_t)b + sizeof *b + sz) & ~(uintptr_t)(HEAP_PURGE_ALIGN - 1);

      /* The block is on no list until it is purged.  With --native, the
         purge is a call of the loader (about 1 ms for 1 to 16 MB); under the
         lock it made the other threads wait.  */
      emu_unlock(&heap_lock);
      if (hi > lo)
        emu_discard((void*)lo, hi - lo);
      emu_lock(&heap_lock);
      b->size |= BLK_PURGED;
      /* At the end, so that malloc takes the blocks that have pages first. */
      int i = heap_bin(sz, &c);
      b->next = 0;
      if (heap_tails[i])
        heap_tails[i]->next = b;
      else
        heap_bins[i] = b;
      heap_tails[i] = b;
      emu_unlock(&heap_lock);
      return;
    }
    heap_dirty += sz;
  }
  int i = heap_bin(sz, &c);
  if (sz > HEAP_CARVE && !heap_bins[i])
    heap_tails[i] = b;
  b->next = heap_bins[i];
  heap_bins[i] = b;
  emu_unlock(&heap_lock);
}

/* Layout of malloc_statistics_t of <malloc/malloc.h>; the zone is ignored.  The
   emulator has no memory beyond the blocks, so size_allocated is the maximum of
   size_in_use.  */
struct emu_malloc_statistics {
  unsigned blocks_in_use;
  size_t size_in_use, max_size_in_use, size_allocated;
};

void malloc_zone_statistics(void* zone, struct emu_malloc_statistics* st) {
  (void)zone;
  st->blocks_in_use = heap_blocks;
  st->size_in_use = heap_in_use;
  st->max_size_in_use = heap_in_use_max;
  st->size_allocated = heap_in_use_max;
}

void* calloc(size_t a, size_t b) {
  size_t n;
  void* p;

  if (b && a > (size_t)-1 / b) {
    errno = ENOMEM;
    return 0;
  }
  n = a * b;
  p = malloc(n);

  if (p)
    memset(p, 0, n);
  return p;
}

/* The usable size of a block of malloc, 0 for a pointer that malloc did not return (malloc_size, libc/malloc/malloc-zone.c,
   asks the other zones then), and the size that a request of n bytes gets. */
size_t emu_heap_size(const void* p) {
  uintptr_t a = (uintptr_t)p;

  if (!p || (a & 15) || a < heap_lo + sizeof(struct blk) || a >= heap_hi)
    return 0;

  const struct blk* b = (const struct blk*)p - 1;

  if (b->size & BLK_ALIGNED)
    b = b->next;
  if ((uintptr_t)b < heap_lo || (uintptr_t)b >= heap_hi || b->next != (struct blk*)((uintptr_t)b ^ BLK_MAGIC))
    return 0;
  return blk_usable(b);
}

size_t malloc_good_size(size_t n) {
  size_t sz;

#ifdef __LP64__
  if (n > HEAP_DARWIN_SMALL && n <= HEAP_BIG) {
    size_t page = (size_t)getpagesize();

    return (n + page - 1) & ~(page - 1);
  }
#endif
  if (n > HEAP_BIG)
    return ((n + sizeof(struct blk) + 0xfff) & ~(size_t)0xfff) - sizeof(struct blk);
  heap_bin(n, &sz);
  return sz;
}

void* realloc(void* p, size_t n) {
  struct blk* b;
  void* q;

  if (!p)
    return malloc(n);
  if (!n) { /* macOS frees the block and returns a minimum-size one */
    free(p);
    return malloc(0);
  }

  b = (struct blk*)p - 1;
  if (blk_usable(b) >= n)
    return p;
  q = malloc(n);

  if (!q)
    return 0;
  memcpy(q, p, blk_usable(b));
  free(p);
  return q;
}

/* ---- stdlib.h ---- */

int atexit(void (*f)(void)) {
  int r = -1;

  emu_lock(&atexit_lock);
  if (atexit_n != MAXATEXIT) {
    atexit_fn[atexit_n++] = f;
    r = 0;
  }
  emu_unlock(&atexit_lock);
  return r;
}

/* The atexit functions in LO..HI, for dlclose (emu_finalize_range in cxa-atexit.h), the last one first. */
void emu_atexit_finalize_range(uintptr_t lo, uintptr_t hi) {
  for (;;) {
    void (*f)(void) = 0;

    emu_lock(&atexit_lock);
    for (int i = atexit_n; i > 0; i--)
      if ((uintptr_t)atexit_fn[i - 1] >= lo && (uintptr_t)atexit_fn[i - 1] < hi) {
        f = atexit_fn[i - 1];
        memmove(atexit_fn + i - 1, atexit_fn + i, (atexit_n - i) * sizeof *atexit_fn);
        atexit_n--;
        break;
      }
    emu_unlock(&atexit_lock);
    if (!f)
      break;
    f();
  }
}

void exit(int status) {
  emu_tlv_run_dtors();
  for (;;) { /* a handler may register more; none runs under the lock */
    void (*f)(void);

    emu_lock(&atexit_lock);
    f = atexit_n ? atexit_fn[--atexit_n] : 0;
    emu_unlock(&atexit_lock);
    if (!f)
      break;
    f();
  }

  emu_stdio_exit();
  _exit(status);
}

void _exit(int status) {
  __armv7run_exit(status);
}

/* The loader binds every import at load time: a call of dyld's lazy binder is a bug. */
void dyld_stub_binder(void) {
  static const char m[] = "dyld_stub_binder called: the loader binds all imports at load time\n";
  write(2, m, sizeof m - 1);
  abort();
}

/* Darwin's abort flushes the open streams first (glibc does not). */
void abort(void) {
  emu_stdio_exit();
  emu_abort_signal();
  __armv7run_abort();
}

int abs(int x) {
  return x < 0 ? -x : x;
}

long labs(long x) {
  return x < 0 ? -x : x;
}

long long llabs(long long x) {
  return x < 0 ? -x : x;
}

/* The structures of Darwin's stdlib.h and inttypes.h: quotient first. Division truncates toward zero. */
div_t div(int a, int b) {
  div_t r = {a / b, a % b};
  return r;
}

ldiv_t ldiv(long a, long b) {
  ldiv_t r = {a / b, a % b};
  return r;
}

lldiv_t lldiv(long long a, long long b) {
  lldiv_t r = {a / b, a % b};
  return r;
}

imaxdiv_t imaxdiv(intmax_t a, intmax_t b) {
  imaxdiv_t r = {a / b, a % b};
  return r;
}

/* The common part of strtol and strtoul. maxv is the largest value of the type; the result is returned as the bit
   pattern of the (possibly negative) value, with maxv or the minimum value on overflow and ERANGE in errno. */
static unsigned long long strto_core(const char* s, char** e, int base, unsigned long long maxv, int issigned) {
  const char* p = s;
  unsigned long long r = 0, limit, cutoff;
  int neg = 0, any = 0, over = 0, cutlim;

  if (base < 0 || base == 1 || base > 36) {
    errno = EINVAL;
    if (e)
      *e = (char*)s;
    return 0;
  }

  while (isspace((unsigned char)*p))
    p++;
  if (*p == '-' || *p == '+')
    neg = *p++ == '-';
  if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X') && isxdigit((unsigned char)p[2]))
    p += 2, base = 16;
  else if (base == 0)
    base = p[0] == '0' ? 8 : 10;

  limit = issigned && neg ? maxv + 1 : maxv;
  cutoff = limit / base;
  cutlim = (int)(limit % base);

  for (;; p++) {
    int d;

    if (*p >= '0' && *p <= '9')
      d = *p - '0';
    else if (*p >= 'a' && *p <= 'z')
      d = *p - 'a' + 10;
    else if (*p >= 'A' && *p <= 'Z')
      d = *p - 'A' + 10;
    else
      break;
    if (d >= base)
      break;
    any = 1;

    if (over || r > cutoff || (r == cutoff && d > cutlim))
      over = 1;
    else
      r = r * base + d;
  }

  if (e)
    *e = (char*)(any ? p : s);

  if (!any) /* Darwin reports "no conversion" in errno, which glibc does not */
    errno = EINVAL;

  if (over) {
    errno = ERANGE;
    return issigned && neg ? 0 - (maxv + 1) : maxv;
  }

  return neg ? 0 - r : r;
}

unsigned long long strtoull(const char* s, char** e, int b) {
  return strto_core(s, e, b, ~0ULL, 0);
}

long long strtoll(const char* s, char** e, int b) {
  return (long long)strto_core(s, e, b, 0x7fffffffffffffffULL, 1);
}

unsigned long strtoul(const char* s, char** e, int b) {
  return (unsigned long)strto_core(s, e, b, ~0UL, 0);
}

long strtol(const char* s, char** e, int b) {
  return (long)strto_core(s, e, b, (unsigned long)LONG_MAX, 1);
}

intmax_t strtoimax(const char* s, char** e, int b) {
  return (intmax_t)strto_core(s, e, b, 0x7fffffffffffffffULL, 1);
}

uintmax_t strtoumax(const char* s, char** e, int b) {
  return (uintmax_t)strto_core(s, e, b, ~0ULL, 0);
}

long long strtoq(const char* s, char** e, int b) {
  return strtoll(s, e, b);
}

unsigned long long strtouq(const char* s, char** e, int b) {
  return strtoull(s, e, b);
}

double atof(const char* s) {
  return strtod(s, 0);
}

int atoi(const char* s) {
  return (int)strtol(s, 0, 10);
}

long atol(const char* s) {
  return strtol(s, 0, 10);
}

long long atoll(const char* s) {
  return strtoll(s, 0, 10);
}

void* bsearch(const void* key, const void* base, size_t n, size_t sz,
              int (*cmp)(const void*, const void*)) {
  size_t lo = 0, hi = n;

  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    const char* p = (const char*)base + mid * sz;
    int c = cmp(key, p);

    if (!c)
      return (void*)p;
    if (c < 0)
      hi = mid;
    else
      lo = mid + 1;
  }

  return 0;
}

char* getenv(const char* name) {
  char** e;
  char* r = 0;
  size_t n = strlen(name);

  emu_lock(&env_lock);
  for (e = environ; e && *e; e++)
    if (!strncmp(*e, name, n) && (*e)[n] == '=') {
      r = *e + n + 1;
      break;
    }

  emu_unlock(&env_lock);
  /* The environment of a program starts empty (--env), but a program that looks for a tool (Clang for the linker)
     searches PATH: without a PATH of its own it gets the one that execvp uses. */
  if (!r && n == 4 && !strcmp(name, "PATH"))
    return "/usr/local/bin:/usr/bin:/bin";
  return r;
}

/* Only memory that the libc allocated for the environment is written over or freed: the strings of setenv, listed in
   env_owned, and env_array. The strings of putenv, the initial environment on the stack and the arrays and strings
   that the program put there stay as they are. */
static size_t env_owned_index(const char* s) {
  size_t i;

  for (i = 0; i < env_owned_count; i++)
    if (env_owned[i] == s)
      break;

  return i;
}

static void env_own(char* s) {
  if (env_owned_count == env_owned_room) {
    size_t room = env_owned_room * 2 + 16;
    char** v = realloc(env_owned, room * sizeof(char*));

    if (!v)
      return; /* the string is never freed */

    env_owned = v;
    env_owned_room = room;
  }

  env_owned[env_owned_count++] = s;
}

/* A string that left the environment. The heap reports 0 for a block that the program has freed itself. */
static void env_release(char* s) {
  size_t i = env_owned_index(s);

  if (i == env_owned_count)
    return;

  env_owned[i] = env_owned[--env_owned_count];

  if (emu_heap_size(s))
    free(s);
}

/* Adds S to the environment of COUNT entries. The array is allocated anew when it is not ours or full. */
static int env_append(char* s, size_t count) {
  char** v = environ;

  if (v != env_array || emu_heap_size(v) < (count + 2) * sizeof(char*)) {
    v = malloc((2 * count + 8) * sizeof(char*));

    if (!v) {
      errno = ENOMEM;
      return -1;
    }

    if (count)
      memcpy(v, environ, count * sizeof(char*));
    if (environ == env_array && emu_heap_size(env_array))
      free(env_array);
    environ = env_array = v;
  }

  v[count] = s;
  v[count + 1] = 0;
  return 0;
}

static int setenv_locked(const char* name, const char* value, int overwrite) {
  char** e;
  char* s;
  size_t n, vl, count = 0;

  if (!name || !*name || strchr(name, '=')) {
    errno = EINVAL;
    return -1;
  }

  n = strlen(name);
  vl = strlen(value);

  for (e = environ; e && *e; e++, count++)
    if (!strncmp(*e, name, n) && (*e)[n] == '=')
      break;

  if (e && *e && !overwrite)
    return 0;

  /* The value may be part of the string that it replaces (getenv). */
  if (e && *e && env_owned_index(*e) < env_owned_count && emu_heap_size(*e) >= n + vl + 2) {
    memmove(*e + n + 1, value, vl + 1);
    return 0;
  }

  s = malloc(n + vl + 2);

  if (!s) {
    errno = ENOMEM;
    return -1;
  }

  memcpy(s, name, n);
  s[n] = '=';
  memcpy(s + n + 1, value, vl + 1);

  if (e && *e) {
    char* old = *e;

    *e = s;
    env_release(old);
  } else if (env_append(s, count)) {
    free(s);
    return -1;
  }

  env_own(s);
  return 0;
}

int setenv(const char* name, const char* value, int overwrite) {
  emu_lock(&env_lock);
  int r = setenv_locked(name, value, overwrite);
  emu_unlock(&env_lock);
  return r;
}

int unsetenv(const char* name) {
  char **e, **o;
  char* holds_name = 0;
  size_t n;

  if (!name || !*name || strchr(name, '=')) {
    errno = EINVAL;
    return -1;
  }

  n = strlen(name);

  /* The array may be the one of the stack: shift the pointers in place. */
  emu_lock(&env_lock);
  for (e = o = environ; e && *e; e++)
    if (strncmp(*e, name, n) || (*e)[n] != '=')
      *o++ = *e;
    else if (name >= *e && name <= *e + strlen(*e))
      holds_name = *e; /* released when name is no longer read */
    else
      env_release(*e);

  if (o)
    *o = 0;
  if (holds_name)
    env_release(holds_name);
  emu_unlock(&env_lock);
  return 0;
}

/* The string itself becomes part of the environment, not a copy (as on macOS). */
int putenv(char* str) {
  char *eq = strchr(str, '='), **e;
  size_t n, count = 0;
  int r = 0;

  if (!eq) {
    errno = EINVAL;
    return -1;
  }

  n = eq - str;
  emu_lock(&env_lock);
  for (e = environ; e && *e; e++, count++)
    if (!strncmp(*e, str, n) && (*e)[n] == '=')
      break;

  if (e && *e) {
    char* old = *e;

    *e = str;
    if (old != str)
      env_release(old);
  } else {
    r = env_append(str, count);
  }

  emu_unlock(&env_lock);
  return r;
}

/* ---- ctype ---- */

static void init_ctype(void) {
  int c;

  for (c = 0; c < 256; c++) {
    unsigned t = 0;
    int lower = c >= 'a' && c <= 'z', upper = c >= 'A' && c <= 'Z';
    int digit = c >= '0' && c <= '9';
    int xd = digit || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');

    if (c >= 128)
      continue;
    if (lower || upper)
      t |= _CTYPE_A;
    if (lower)
      t |= _CTYPE_L;
    if (upper)
      t |= _CTYPE_U;
    if (digit)
      t |= _CTYPE_D;
    if (xd)
      t |= _CTYPE_X | (digit ? c - '0' : (c | 32) - 'a' + 10);
    if (c < 32 || c == 127)
      t |= _CTYPE_C;
    if (c == ' ' || (c >= 9 && c <= 13))
      t |= _CTYPE_S;
    if (c == ' ' || c == 9)
      t |= _CTYPE_B;
    if (c >= 32 && c < 127)
      t |= _CTYPE_R;
    if (c > 32 && c < 127)
      t |= _CTYPE_G;
    if (c > 32 && c < 127 && !lower && !upper && !digit)
      t |= _CTYPE_P;
    _DefaultRuneLocale.__runetype[c] = t;
    _DefaultRuneLocale.__maplower[c] = upper ? c + 32 : c;
    _DefaultRuneLocale.__mapupper[c] = lower ? c - 32 : c;
  }
}

/* ---- stdio ---- */

/* The output of the printf family: a buffer, or a stream (buf == NULL, fp != NULL), or only a count
   (buf == NULL, fp == NULL). */
static void sink_flush(struct sink* s) {
  if (!s->buf && s->fp && s->ntmp)
    fwrite(s->tmp, 1, (size_t)s->ntmp, s->fp);
  s->ntmp = 0;
}

static void sink_put(void* ctx, const char* p, size_t n) {
  struct sink* s = ctx;
  size_t i;

  if (!s->buf && !s->fp) {
    s->pos += n;
    return;
  }

  for (i = 0; i < n; i++) {
    if (s->buf) {
      if (s->pos + 1 < s->size)
        s->buf[s->pos] = p[i];
    } else {
      if (s->ntmp == (int)sizeof s->tmp)
        sink_flush(s);
      s->tmp[s->ntmp++] = p[i];
    }

    s->pos++;
  }
}

/* libc/stdio/vformat.c */
extern int __emu_vformat(void (*)(void*, const char*, size_t), void*, const char*, va_list);

static int vformat(struct sink* s, const char* f, va_list ap) {
  return __emu_vformat(sink_put, s, f, ap);
}

int vfprintf(FILE* fp, const char* f, va_list ap) {
  struct sink s;
  int r;
  s.buf = 0;
  s.size = s.pos = 0;
  s.ntmp = 0;
  s.fp = fp;
  flockfile(fp); /* the output of one call stays together */
  r = vformat(&s, f, ap);
  sink_flush(&s);
  r = ferror(fp) ? EOF : r; /* the error flag is sticky, as in the BSD libc */
  funlockfile(fp);
  return r;
}

int vprintf(const char* f, va_list ap) {
  return vfprintf(stdout, f, ap);
}

int vsnprintf(char* b, size_t n, const char* f, va_list ap) {
  struct sink s;
  int r;
  s.buf = b;
  s.size = n;
  s.pos = 0;
  s.ntmp = 0;
  s.fp = NULL;
  r = vformat(&s, f, ap);

  if (n && b)
    b[s.pos < n ? s.pos : n - 1] = 0;
  return r;
}

int vsprintf(char* b, const char* f, va_list ap) {
  return vsnprintf(b, (size_t)-1 >> 1, f, ap);
}

int printf(const char* f, ...) {
  va_list ap;
  int r;
  va_start(ap, f);
  r = vfprintf(stdout, f, ap);
  va_end(ap);
  return r;
}

int fprintf(FILE* fp, const char* f, ...) {
  va_list ap;
  int r;
  va_start(ap, f);
  r = vfprintf(fp, f, ap);
  va_end(ap);
  return r;
}

int sprintf(char* b, const char* f, ...) {
  va_list ap;
  int r;
  va_start(ap, f);
  r = vsnprintf(b, (size_t)-1 >> 1, f, ap);
  va_end(ap);
  return r;
}

int snprintf(char* b, size_t n, const char* f, ...) {
  va_list ap;
  int r;
  va_start(ap, f);
  r = vsnprintf(b, n, f, ap);
  va_end(ap);
  return r;
}

extern void emu_set_progname(const char*);
extern void emu_set_args(int, char**);

int getchar(void) {
  return fgetc(stdin);
}

/* ---- files: the loader passes open, close, read, write and lseek to the host ---- */

char* tmpnam(char* s) {
  static char buf[64];
  static int n;
  char* p = buf;
  int pid = getpid(), i, len = 0;
  char tmp[16];

  if (s)
    p = s;
  strcpy(p, "/tmp/oc-emu-");
  p += strlen(p);

  for (i = pid; i; i /= 10)
    tmp[len++] = '0' + i % 10;
  while (len)
    *p++ = tmp[--len];
  *p++ = '.';
  int k = __atomic_fetch_add(&n, 1, __ATOMIC_RELAXED);
  *p++ = '0' + (k / 10) % 10;
  *p++ = '0' + k % 10;
  *p = 0;
  return s ? s : buf;
}

/* ---- misc ---- */

int __vsnprintf_chk(char* b, size_t n, int fl, size_t os, const char* f, va_list ap) {
  (void)fl;
  (void)os;
  return vsnprintf(b, n, f, ap);
}

int __vsprintf_chk(char* b, int fl, size_t os, const char* f, va_list ap) {
  (void)fl;
  (void)os;
  return vsprintf(b, f, ap);
}

int __snprintf_chk(char* b, size_t n, int fl, size_t os, const char* f, ...) {
  va_list ap;
  int r;
  (void)fl;
  (void)os;
  va_start(ap, f);
  r = vsnprintf(b, n, f, ap);
  va_end(ap);
  return r;
}

int __sprintf_chk(char* b, int fl, size_t os, const char* f, ...) {
  va_list ap;
  int r;
  (void)fl;
  (void)os;
  va_start(ap, f);
  r = vsprintf(b, f, ap);
  va_end(ap);
  return r;
}

int* __error(void) {
  extern int* emu_errno_ptr(void);
  return emu_errno_ptr();
}

void __assert_rtn(const char* fn, const char* file, int line, const char* expr) {
  fprintf(stderr, "Assertion failed: (%s), function %s, file %s, line %d.\n", expr, fn, file, line);
  abort();
}

void __stack_chk_fail(void) {
  fputs("stack smashing detected\n", stderr);
  abort();
}

extern void emu_icache(void*, size_t);

/* The loader flushes the instruction cache of the host (--native on ARM). */
void __clear_cache(void* b, void* e) {
  emu_icache(b, (size_t)((char*)e - (char*)b));
}

void sys_icache_invalidate(void* p, size_t n) {
  emu_icache(p, n);
}

void sys_dcache_flush(void* p, size_t n) {
  (void)p;
  (void)n;
}

typedef long time_t_;

extern int emu_clock_ns(int id, uint64_t* ns);

/* With --fixed-clock both are 0. */
long time(long* t) {
  uint64_t ns = 0;
  long s;

  emu_clock_ns(0, &ns);
  s = (long)(ns / 1000000000u);
  if (t)
    *t = s;
  return s;
}

/* The CPU time of the process in microseconds (CLOCKS_PER_SEC is 1000000). */
long clock(void) {
  uint64_t ns = 0;

  emu_clock_ns(12, &ns);
  return (long)(ns / 1000);
}

/* The SDK declares these as inline functions that are also needed out of line. */
int isalnum(int c) {
  return __istype(c, _CTYPE_A | _CTYPE_D);
}

int isalpha(int c) {
  return __istype(c, _CTYPE_A);
}

int isblank(int c) {
  return __istype(c, _CTYPE_B);
}

int iscntrl(int c) {
  return __istype(c, _CTYPE_C);
}

int isdigit(int c) {
  return __isctype(c, _CTYPE_D);
}

int isgraph(int c) {
  return __istype(c, _CTYPE_G);
}

int islower(int c) {
  return __istype(c, _CTYPE_L);
}

int isprint(int c) {
  return __istype(c, _CTYPE_R);
}

int ispunct(int c) {
  return __istype(c, _CTYPE_P);
}

int isspace(int c) {
  return __istype(c, _CTYPE_S);
}

int isupper(int c) {
  return __istype(c, _CTYPE_U);
}

int isxdigit(int c) {
  return __isctype(c, _CTYPE_X);
}

int toupper(int c) {
  return __toupper(c);
}

int tolower(int c) {
  return __tolower(c);
}

void memset_pattern4(void* d, const void* p, size_t n) {
  size_t i;

  for (i = 0; i < n; i++)
    ((char*)d)[i] = ((const char*)p)[i & 3];
}

void memset_pattern8(void* d, const void* p, size_t n) {
  size_t i;

  for (i = 0; i < n; i++)
    ((char*)d)[i] = ((const char*)p)[i & 7];
}

void memset_pattern16(void* d, const void* p, size_t n) {
  size_t i;

  for (i = 0; i < n; i++)
    ((char*)d)[i] = ((const char*)p)[i & 15];
}

/* ---- startup ---- */

void __libc_init(void* sp) {
  uintptr_t* w = sp;
  int argc = w[0];
  environ = (char**)(w + 1 + argc + 1);
  if (argc > 0)
    emu_set_progname(((char**)(w + 1))[0]);
  emu_set_args(argc, (char**)(w + 1));
  init_ctype();
#if defined(__i386__) || defined(__x86_64__)
  extern void emu_tsd_main(void);
  emu_tsd_main();
#endif
}

//@@data
#include <emu-fork.h>
volatile int heap_lock, atexit_lock, env_lock;
EMU_FORK_LOCK(heap_lock, EMU_RANK_HEAP);
EMU_FORK_LOCK(atexit_lock, EMU_RANK_LIST);
EMU_FORK_LOCK(env_lock, EMU_RANK_ENV);
struct blk *heap_bins[HEAP_NBINS], *heap_tails[HEAP_NBINS];
char *heap_cur, *heap_end;
size_t heap_in_use, heap_in_use_max, heap_cached, heap_dirty;
unsigned heap_threads;
uintptr_t heap_lo, heap_hi;
unsigned heap_blocks;
void (*atexit_fn[MAXATEXIT])(void);
int atexit_n;
char** environ;
char** env_owned;
size_t env_owned_count, env_owned_room;
char** env_array;
_RuneLocale _DefaultRuneLocale;
int the_errno;
uintptr_t __stack_chk_guard = 0x2a3b4c00;
