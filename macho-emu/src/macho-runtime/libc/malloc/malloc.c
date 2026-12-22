/* The heap of the C library.
   tools/split-libc.py cuts one unit per global function out of this file. */
#include "../libc-shared.h"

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
