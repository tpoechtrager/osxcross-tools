/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The heap of the C library.
   tools/split-libc.py cuts one unit per global function out of this file. */
#include "../libc-shared.h"

#include <mrun-direct.h>

/* Size classes with one free list each, no coalescing.  Small blocks are
   cut from chunks of 1 or 4 MiB.  Blocks above HEAP_CARVE get their own mmap
   and stay mapped on their free list for reuse: a fresh mapping costs a call
   of the loader and a page fault per page.  When their pages are more than the
   program has needed in the last seconds (heap_limit), free gives back those
   of the oldest blocks with mrun_discard (BLK_PURGED).  These blocks stay
   mapped, up to HEAP_CACHE_MAX bytes.  Blocks above HEAP_BIG are mapped and
   unmapped for each call.  heap_lock protects the lists and the counters.

   Threads that allocate at the same time would wait for heap_lock most of the
   time, so the blocks up to HEAP_CARVE go through caches (heap_caches), which
   exchange several blocks at once with the heap.  Any free block may lie in
   any cache or in the heap.  A cache keeps at most HEAP_KEEP bytes in all
   classes together.

   The heap has the free blocks of a small class one by one (heap_bins) and in
   lists that a cache takes as a whole (heap_lists).  heap_lock is held for a
   few instructions then, however long the list is: following its links would
   take a cache miss per block, as another thread has used them.

   The operations are separate: heap_get gives a free block, the caches
   move free blocks (BLK_FREE set, the plain capacity in size, next links the
   list), and blk_use makes one a block in use, which is counted once.  */

/* Locks the cache for this thread; NULL if it is locked already.  Two threads can have the same cache, so each cache has
   a lock.  Nobody waits for it: the caller uses the heap instead.  A thread that is suspended while it holds a cache
   therefore blocks neither the others nor fork.  The holder does not wait either: no heap_lock, no call of the loader
   and no callback until cache_release.

   With heap_owned, the threads below HEAP_OWNED have a cache for themselves, the others share the rest.  The lock of
   an owned cache is still needed for fork and for signal handlers that allocate, but its thread takes it with a plain
   store: a locked instruction costs about as much as the rest of malloc.  Another thread only looks at the lock in fork,
   which sets heap_closed first and then makes the CPUs of all threads complete their stores (membarrier).  So fork sees
   the lock, or this thread sees heap_closed.  */
static struct heap_cache* cache_try(void) {
  struct heap_cache* h = 0;

#ifdef __x86_64__
  if (heap_owned)
    __asm__ volatile("movq %%gs:-16, %0" : "=r"(h)); /* struct thr */
  if (h) {
    if (h->lock)
      return 0;
    h->lock = 1;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    if (heap_closed) {
      h->lock = 0;
      return 0;
    }
  } else
#endif
  {
    int c = 0;

    h = &heap_caches[HEAP_OWNED + mrun_tself() % HEAP_SHARED];
    if (!__atomic_compare_exchange_n(&h->lock, &c, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
      return 0;
  }
  HEAP_TEST(void (*test)(void) = __atomic_load_n(&heap_test_held, __ATOMIC_ACQUIRE); if (test) test();)
  return h;
}

static void cache_release(struct heap_cache* h) {
  __atomic_store_n(&h->lock, 0, __ATOMIC_RELEASE);
}

/* Takes heap_lock.  It is held for less time than it takes to put a thread to sleep and to wake it.  Green threads do not
   run at the same time, so they do not spin; only the real threads with mrun_direct are known here.  */
static void heap_enter(void) {
#ifdef __x86_64__
  for (int i = 0; mrun_direct_yield && i < 200; i++) {
    int c = 0;

    if (!heap_lock && __atomic_compare_exchange_n(&heap_lock, &c, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
      return;
    __builtin_ia32_pause();
  }
#endif
  mrun_lock(&heap_lock);
}

/* The counters wrap around: a cache whose blocks are freed into another one counts up without end, and the sum of all
   is right again modulo the width of size_t.  malloc_zone_statistics reads them without the locks.  */
static void count_add(size_t* counter, size_t n) {
  __atomic_store_n(counter, *counter + n, __ATOMIC_RELAXED);
}

static size_t count_get(const size_t* counter) {
  return __atomic_load_n(counter, __ATOMIC_RELAXED);
}

/* heap_lo and heap_hi span the memory of the heap: mrun_heap_size recognizes a pointer that malloc did not return and
   reports 0 for it, as Apple's malloc_size does. They change when memory is mapped, before a block of it is given out;
   mrun_heap_size reads them without the lock. */
static void heap_span(const void* p, size_t n) {
  uintptr_t lo = (uintptr_t)p, hi = lo + n;

  if (lo < heap_lo || !heap_lo)
    __atomic_store_n(&heap_lo, lo, __ATOMIC_RELAXED);
  if (hi > heap_hi)
    __atomic_store_n(&heap_hi, hi, __ATOMIC_RELAXED);
}

static void* heap_map(size_t n) {
  HEAP_TEST(if (heap_test_no_memory) return 0;)
  void* p = mmap(0, n, 3, 0x1002, -1, 0);

  if ((intptr_t)p == -1 || !p)
    return 0;
  heap_span(p, n);
  return p;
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

/* Makes the free block B of capacity sz a block in use, for a request of n bytes. Above HEAP_DARWIN_SMALL it gets the
   size of such a request on Darwin: whole pages. */
static void blk_use(struct blk* b, size_t sz, size_t n) {
  b->size = sz;
  b->next = (struct blk*)((uintptr_t)b ^ BLK_MAGIC);
#ifdef __LP64__
  if (sz > HEAP_DARWIN_SMALL && sz <= HEAP_BIG) {
    size_t page = (size_t)getpagesize(), d = (n + page - 1) & ~(page - 1);

    b->size = sz | BLK_REQ | ((d >> 4) << 32);
  }
#else
  (void)n;
#endif
}

static void heap_note_max(size_t n) {
  size_t max = count_get(&heap_in_use_max);

  while ((intptr_t)n > (intptr_t)max &&
         !__atomic_compare_exchange_n(&heap_in_use_max, &max, n, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
    ;
}

/* Under heap_lock.  Adds to the blocks in use what the heap gave out or got back itself (BLOCKS and BYTES), and what
   the cache H did since it was here last (another thread may be using H now).  What the other caches did meanwhile is
   not in the sum yet, nor is a list that a thread has taken out of a cache and not brought here.  The maximum can be
   too low or too high by both: usually by up to HEAP_KEEP for each cache in use.  */
static void heap_account(struct heap_cache* h, size_t blocks, size_t bytes) {
  count_add(&heap_blocks, blocks);
  count_add(&heap_in_use, bytes);
  if (h) {
    size_t now = count_get(&h->bytes);

    count_add(&heap_in_caches, now - h->counted);
    h->counted = now;
  }
  heap_note_max(heap_in_use + heap_in_caches);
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

/* Puts the free block B of capacity sz > HEAP_CARVE into its class: one with pages at the front, so that malloc takes
   the block that was freed last, one without at the end. */
static void big_link(struct big* b, size_t sz) {
  size_t c;
  int i = heap_bin(sz, &c), purged = !!(b->h.size & BLK_PURGED);
  struct big_list* l = &heap_ages[purged];
  struct big *first = (struct big*)heap_bins[i], *last = (struct big*)heap_tails[i];

  b->prev = purged ? last : 0;
  b->h.next = purged ? 0 : &first->h;
  if (purged && last)
    last->h.next = &b->h;
  else
    heap_bins[i] = &b->h;
  if (!purged && first)
    first->prev = b;
  else
    heap_tails[i] = &b->h;

  b->newer = 0;
  b->older = l->newest;
  *(b->older ? &b->older->newer : &l->oldest) = b;
  l->newest = b;
  heap_cached += sz;
  if (!purged)
    count_add(&heap_dirty, sz);
}

static void big_unlink(struct big* b, size_t sz) {
  size_t c;
  int i = heap_bin(sz, &c), purged = !!(b->h.size & BLK_PURGED);
  struct big_list* l = &heap_ages[purged];
  struct big* next = (struct big*)b->h.next;

  *(b->prev ? &b->prev->h.next : &heap_bins[i]) = b->h.next;
  if (next)
    next->prev = b->prev;
  else
    heap_tails[i] = b->prev ? &b->prev->h : 0;

  *(b->older ? &b->older->newer : &l->oldest) = b->newer;
  *(b->newer ? &b->newer->older : &l->newest) = b->older;
  heap_cached -= sz;
  if (!purged)
    count_add(&heap_dirty, -sz);
}

/* Whether the program uses little memory. */
static int heap_few(void) {
  return count_get(&heap_in_use) + count_get(&heap_in_caches) <= HEAP_FEW;
}

/* Takes a free block of capacity sz off the list of bin I. */
static struct blk* heap_pop(int i, size_t sz) {
  struct blk* b = heap_bins[i];

  if (!b)
    return 0;
  if (sz > HEAP_CARVE)
    big_unlink((struct big*)b, sz);
  else
    heap_bins[i] = b->next;
  return b;
}

/* Cuts a block of capacity sz from the chunk. */
static struct blk* heap_cut(size_t sz) {
  struct blk* b = (struct blk*)heap_cur;

  if ((size_t)(heap_end - heap_cur) < sz + sizeof *b)
    return 0;
  heap_cur += sz + sizeof *b;
  HEAP_TEST(heap_test_blocks++;)
  return b;
}

static struct blk* heap_get(int i, size_t sz) {
  struct blk* b = heap_pop(i, sz);

  if (b)
    return b;
  if (sz > HEAP_CARVE)
    return heap_map(sz + sizeof *b);
  if ((b = heap_cut(sz)))
    return b;

  size_t size = heap_few() ? HEAP_CHUNK : HEAP_CHUNK_LARGE;
  char* c = heap_map(size);

  if (!c)
    return 0;
  heap_cur = c;
  heap_end = c + size;
  return heap_cut(sz);
}

/* The list after the one that starts with block B in heap_lists.  The link is in the header of B: the block itself stays
   clear, and a program that writes to freed memory does not damage it.  LP64: in size, whose value is below 1 << 20 for
   these blocks.  Otherwise in the last word of the header.  */
static struct blk* list_next(const struct blk* b) {
#ifdef __LP64__
  return (struct blk*)(b->size >> 20 << 4);
#else
  return ((struct blk* const*)b)[3];
#endif
}

static void list_link(struct blk* b, struct blk* next) {
#ifdef __LP64__
  b->size = (b->size & 0xfffff) | (uintptr_t)next >> 4 << 20;
#else
  ((struct blk**)b)[3] = next;
#endif
}

/* Takes a list of bin I, or only its first block without WHOLE.  blk_use removes the link from the header.  */
static struct blk* list_pop(int i, int whole) {
  struct blk *b = heap_lists[i], *next;

  if (!b)
    return 0;
  next = list_next(b);
  if (!whole && b->next) {
    list_link(b->next, next);
    next = b->next;
  }
  heap_lists[i] = next;
  return b;
}

/* Puts the N blocks from FIRST to LAST, BYTES with their headers, into bin I of the locked cache H. */
static void cache_put(struct heap_cache* h, int i, struct blk* first, struct blk* last, size_t n, size_t bytes) {
  last->next = h->bins[i].first;
  h->bins[i].first = first;
  h->bins[i].n += n;
  h->held += bytes;
}

/* The number of blocks of capacity sz, a class up to HEAP_CARVE, in a list for a cache. */
static size_t cache_batch(size_t sz) {
  size_t n = HEAP_BATCH_BYTES / (sz + sizeof(struct blk));

  return n > HEAP_BATCH ? HEAP_BATCH : n ? n : 1;
}

/* cache_put with BYTES that would exceed HEAP_KEEP.  Before, the older half of each class leaves the cache: the blocks
   freed last are still in the cache of the CPU.  At most half of the bytes stay.  Releases the cache.  */
static __attribute__((noinline)) void cache_put_full(struct heap_cache* h, int i, struct blk* first, struct blk* last,
                                                     size_t n, size_t bytes) {
  struct blk *rest[HEAP_CACHE_BINS], *end[HEAP_CACHE_BINS]; /* the first and the last list */

  for (int k = 0; k < HEAP_CACHE_BINS; k++) {
    struct blk** b = &h->bins[k].first;
    size_t keep = h->bins[k].n / 2;

    if (*b)
      h->held -= (h->bins[k].n - keep) * (blk_cap(*b) + sizeof **b);
    h->bins[k].n = keep;
    while (keep--)
      b = &(*b)->next;
    rest[k] = *b;
    *b = 0;
  }
  cache_put(h, i, first, last, n, bytes);
  cache_release(h);

  for (int k = 0; k < HEAP_CACHE_BINS; k++) {
    const size_t most = rest[k] ? cache_batch(blk_cap(rest[k])) : 0;

    for (struct blk *b = end[k] = rest[k], *next; b; b = next) {
      for (size_t m = 1; m < most && b->next; m++)
        b = b->next;
      next = b->next;
      b->next = 0;
      list_link(end[k], next);
      if (next)
        end[k] = next;
    }
  }

  heap_enter();
  for (int k = 0; k < HEAP_CACHE_BINS; k++)
    if (rest[k]) {
      list_link(end[k], heap_lists[k]);
      heap_lists[k] = rest[k];
    }
  heap_account(h, 0, 0);
  mrun_unlock(&heap_lock);
}

/* Gives the N blocks that heap_alloc took from the heap for the cache to it, or back if it is locked or has blocks of
   the class. */
static void cache_refill(int i, struct blk* first, struct blk* last, size_t n, size_t bytes) {
  struct heap_cache* h = cache_try();

  if (h && !h->bins[i].n) {
    if (h->held + bytes > HEAP_KEEP) {
      cache_put_full(h, i, first, last, n, bytes);
      return;
    }
    cache_put(h, i, first, last, n, bytes);
    cache_release(h);
    return;
  }
  if (h)
    cache_release(h);

  last->next = 0;
  heap_enter();
  list_link(first, heap_lists[i]);
  heap_lists[i] = first;
  mrun_unlock(&heap_lock);
}

/* A block of the heap for a request of n bytes.  With a cache H, which had no block of the class, some more go there: a
   list, or else single blocks and new ones, but no chunk is mapped for them.  The cache is not locked meanwhile, so
   another thread may have filled it.  */
static void* heap_alloc(size_t n, struct heap_cache* h) {
  struct blk *b, *next, *more = 0, *last = 0;
  size_t sz, count = 0, cut = 0;
  char* c = 0;
  int i = 0;

  if (n > (size_t)-1 / 2)
    return 0;
  if (n > HEAP_BIG)
    sz = ((n + sizeof *b + 0xfff) & ~(size_t)0xfff) - sizeof *b;
  else
    i = heap_bin(n, &sz);

  /* Before the lock: armv6 and armv7 divide with a function outside __mrunlibc, where a signal handler that allocates
     may run. */
  size_t most = h ? cache_batch(sz) : 0, few = most / HEAP_LESS;

  if (heap_few())
    most = few;

  heap_enter();
  if (sz <= HEAP_CARVE && (b = list_pop(i, !!h))) {
    heap_account(h, 1, sz);
    mrun_unlock(&heap_lock);
    if (h)
      for (next = more = b->next; next; next = next->next, count++)
        last = next;
    blk_use(b, sz, n);
    if (more)
      cache_refill(i, more, last, count, count * (sz + sizeof *b));
    return b + 1;
  }

  b = n > HEAP_BIG ? heap_map(sz + sizeof *b) : heap_get(i, sz);
  if (b) {
    HEAP_TEST(if (sz > HEAP_CARVE && !(b->size & BLK_FREE)) heap_test_blocks++;)
    heap_account(h, 1, sz);
    if (sz > HEAP_CARVE && sz <= HEAP_BIG && (heap_large += sz) > heap_peak[0])
      heap_peak[0] = heap_large;
  }
  if (b && h) {
    for (count = 1; count < few && (next = heap_pop(i, sz)); count++)
      last = more ? (last->next = next) : (more = next);
    for (c = heap_cur; count + cut < most && heap_cut(sz);)
      cut++;
  }
  mrun_unlock(&heap_lock);

  /* These follow each other.  Writing their headers takes page faults, so it is done without the lock. */
  for (; cut; cut--, count++, c += sz + sizeof *b) {
    next = (struct blk*)c;
    next->size = sz | BLK_FREE;
    last = more ? (last->next = next) : (more = next);
  }

  if (!b)
    return 0;
  if (sz > HEAP_CARVE)
    __atomic_store_n(&heap_caches[mrun_tself() % HEAP_CACHES].fresh, b->size & BLK_FREE ? 0 : b, __ATOMIC_RELAXED);
  blk_use(b, sz, n);

  if (more)
    cache_refill(i, more, last, count - 1, (count - 1) * (sz + sizeof *b));
  return b + 1;
}

void* malloc(size_t n) {
  struct heap_cache* h = 0;

  if (n <= HEAP_CARVE && (h = cache_try())) {
    size_t sz;
    int i = heap_bin(n, &sz);
    struct blk* b = h->bins[i].first;

    if (b) {
      HEAP_TEST(if (b->size != (sz | BLK_FREE)) abort();)
      h->bins[i].first = b->next;
      h->bins[i].n--;
      h->held -= sz + sizeof *b;
      count_add(&h->blocks, 1);
      count_add(&h->bytes, sz);
      cache_release(h);
      blk_use(b, sz, n);
      return b + 1;
    }
    cache_release(h);
  }

  void* p = heap_alloc(n, h);

  if (!p)
    errno = ENOMEM;
  return p;
}

/* A second header before the aligned address points to the real block.  Its size is the room from that address on, for
   malloc_size and realloc.  */
void* mrun_aligned(size_t align, size_t size) {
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
  r->size = (blk_usable(b) - (q - p)) | BLK_ALIGNED;
  r->next = b;
  return q;
}

/* Frees block B of capacity sz into a cache.  0: it is locked.  */
static int cache_free(struct blk* b, size_t sz) {
  struct heap_cache* h = cache_try();
  size_t c;
  int i = heap_bin(sz, &c);

  if (!h)
    return 0;
  b->size = sz | BLK_FREE;
  count_add(&h->blocks, (size_t)-1);
  count_add(&h->bytes, -sz);
  if (h->held + sz + sizeof *b > HEAP_KEEP) {
    cache_put_full(h, i, b, b, 1, sz + sizeof *b);
    return 1;
  }
  cache_put(h, i, b, b, 1, sz + sizeof *b);
  cache_release(h);
  return 1;
}

#ifdef HEAP_CHECK
/* Aborts when the header of a block in use is not one that blk_use or mrun_aligned wrote.  Free blocks are left to the
   caller.  */
static void check_header(const struct blk* b) {
  if (b->size & BLK_ALIGNED) {
    const struct blk* real = b->next;

    if ((uintptr_t)real < __atomic_load_n(&heap_lo, __ATOMIC_RELAXED) || real >= b || (real->size & BLK_ALIGNED))
      abort();
    if (!(real->size & BLK_FREE) && b->size != ((blk_usable(real) - (size_t)((const char*)b - (const char*)real)) | BLK_ALIGNED))
      abort();
    b = real;
  }
  if (b->size & BLK_FREE)
    return;

  size_t sz = blk_cap(b), flags = 0, c;

  if (sz > HEAP_BIG) {
    c = ((sz + sizeof *b + 0xfff) & ~(size_t)0xfff) - sizeof *b;
  } else {
    heap_bin(sz, &c);
#ifdef __LP64__
    if (sz > HEAP_DARWIN_SMALL) { /* the size for malloc_size: whole pages, more than the class below has */
      size_t use = blk_usable(b);

      if (use > sz || use <= sz / 2 || use & ((size_t)getpagesize() - 1))
        abort();
      flags = BLK_REQ | ((use >> 4) << 32);
    }
#endif
  }
  if (c != sz || b->size != (sz | flags) || b->next != (struct blk*)((uintptr_t)b ^ BLK_MAGIC))
    abort();
}
#endif

extern int mrun_clock_ns(int id, unsigned long long* ns); /* libc/mach/host-info.c */

/* The bytes of free blocks above HEAP_CARVE that may keep their pages.  A program that frees its large blocks and
   allocates them again soon gets them back without page faults: the blocks in use and the free ones together may have as
   much as the most that was in use in this period and the one before, and a quarter more, because a free block only fits
   its class.  When a program needs less than before, the limit falls with the next calls of free.  */
static size_t heap_limit(unsigned long long now) {
  if ((long long)(now - heap_period) >= HEAP_PERIOD) { /* another thread can have been here with a later time */
    heap_peak[1] = heap_peak[0];
    heap_peak[0] = heap_large;
    heap_period = now;
  }

  size_t peak = heap_peak[heap_peak[1] > heap_peak[0]], more = peak - heap_large;

  if (more >= HEAP_DIRTY_MAX || peak / 4 >= HEAP_DIRTY_MAX - more)
    return HEAP_DIRTY_MAX;
  more += peak / 4;
  return more > HEAP_DIRTY_MIN ? more : HEAP_DIRTY_MIN;
}

/* Under heap_lock, which it releases meanwhile.  Gives back the pages of the oldest free blocks above the limit, and
   unmaps blocks above HEAP_CACHE_MAX, first those without pages.  After a block of sz bytes was freed, it stops at that
   and HEAP_DIRTY_MIN more: one call of free does not pay for a much larger use before.  */
static void heap_trim(size_t sz, size_t limit) {
  for (size_t done = 0; done < sz + HEAP_DIRTY_MIN;) {
    int unmap = heap_cached > HEAP_CACHE_MAX;
    struct big* b = heap_dirty > limit || (unmap && !heap_ages[1].oldest) ? heap_ages[0].oldest : unmap ? heap_ages[1].oldest : 0;

    if (!b)
      return;
    size_t cap = blk_cap(&b->h);

    /* The block is on no list until its pages are gone.  With --native, that is a call of the loader (about 1 ms for 1
       to 16 MB); under the lock it made the other threads wait.  */
    big_unlink(b, cap);
    HEAP_TEST(heap_test_blocks -= unmap;)
    mrun_unlock(&heap_lock);
    if (unmap) {
      munmap(b, cap + sizeof b->h);
    } else {
      /* The pages from the first boundary after the header to the end of the mapping. The last page holds only a few bytes
         of the block, but a huge page goes back only as a whole. */
      uintptr_t lo = ((uintptr_t)(b + 1) + HEAP_PURGE_ALIGN - 1) & ~(uintptr_t)(HEAP_PURGE_ALIGN - 1);
      uintptr_t page = (uintptr_t)getpagesize(), hi = ((uintptr_t)(b + 1) + cap + page - 1) & ~(page - 1);

      mrun_discard((void*)lo, hi - lo);
    }
    heap_enter();
    if (!unmap) {
      b->h.size |= BLK_PURGED;
      big_link(b, cap);
    }
    done += cap;
  }
}

/* Aborts when P is free already, unless two threads free it at the same moment. */
void free(void* p) {
  struct blk* b;
  size_t sz;

  if (!p)
    return;
  b = (struct blk*)p - 1;
  HEAP_TEST(check_header(b);)

  if (b->size & BLK_ALIGNED)
    b = b->next;
  if (b->size & BLK_FREE)
    abort(); /* double free */
  sz = blk_cap(b);
  /* macOS clears small blocks on free, and programs that read freed memory rely on it without knowing. From p, not
     from the block: the header of an aligned block must stay. */
  if (sz <= HEAP_ZERO_ON_FREE)
    memset(p, 0, (char*)(b + 1) + sz - (char*)p);
  if (sz <= HEAP_CARVE && cache_free(b, sz))
    return;

  /* Up to the smallest limit no time is needed.  Without the lock: the next call corrects a wrong decision. */
  int trim = sz > HEAP_CARVE && sz <= HEAP_BIG && count_get(&heap_dirty) + sz > HEAP_DIRTY_MIN;
  unsigned long long now = 0;

  if (trim)
    mrun_clock_ns(6, &now);

  heap_enter();
  b->size = sz | BLK_FREE;
  heap_account(0, (size_t)-1, -sz);

  if (sz > HEAP_BIG) {
    HEAP_TEST(heap_test_blocks--;)
    mrun_unlock(&heap_lock);
    munmap(b, sz + sizeof *b);
    return;
  }

  if (sz > HEAP_CARVE) {
    heap_large -= sz;
    big_link((struct big*)b, sz);
    if (trim)
      heap_trim(sz, heap_limit(now));
  } else {
    size_t c;
    int i = heap_bin(sz, &c);

    b->next = heap_bins[i];
    heap_bins[i] = b;
  }
  mrun_unlock(&heap_lock);
}

#ifdef __x86_64__
/* The commands of membarrier.  Not the private ones: a child of vfork has the memory of this process, but it is another
   process for the kernel.  */
#define BARRIER 2
#define BARRIER_REGISTER 4

/* Startup: turns on heap_owned if fork can close the caches (see cache_try).  Without real threads the caches stay
   shared.  Returns heap_owned.  */
int mrun_heap_own(void) {
  heap_owned = mrun_direct_barrier && !mrun_direct_barrier(BARRIER_REGISTER) && !mrun_direct_barrier(BARRIER);
  return heap_owned;
}

/* The cache that belongs to the new thread with the number ID, 0 if it has none.  The threads that had the number before
   do not run any more.  */
struct heap_cache* mrun_heap_cache(int id) {
  int n = __atomic_load_n(&heap_owned, __ATOMIC_RELAXED);

  if (!n || id >= HEAP_OWNED)
    return 0;
  while (n <= id && !__atomic_compare_exchange_n(&heap_owned, &n, id + 1, 0, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED))
    ;
  return &heap_caches[id];
}
#endif

/* fork: a thread that holds a cache does not exist in the child.  This takes all caches that are free, after the locks
   of the C library, so that fork waits for nothing while it holds them, and notes them in free_in_child.  An owned cache
   is not locked: heap_closed keeps its thread out.  */
void mrun_heap_fork(void) {
#ifdef __x86_64__
  if (heap_owned) {
    heap_closed = 1;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);

    int failed = !!mrun_direct_barrier(BARRIER);

    /* A thread that raises heap_owned later finds heap_closed set. */
    for (int i = 0; i < heap_owned; i++)
      heap_caches[i].free_in_child = !failed && !heap_caches[i].lock;
  }
#endif
  for (int i = HEAP_OWNED; i < HEAP_CACHES; i++) {
    int c = 0;

    heap_caches[i].free_in_child =
        __atomic_compare_exchange_n(&heap_caches[i].lock, &c, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
  }
  HEAP_TEST(if (heap_test_closed) heap_test_closed();)
}

/* In both processes, with the locks of the C library held: no call of a function that the program can replace, such as
   memset.  A cache that fork did not get stays locked in the child, as its lists may be half changed.  If its holder was
   another thread, the child uses the heap instead and the free blocks of the cache are lost there.  If fork was called
   by a signal handler that interrupted the holder, the holder goes on after the handler and releases the cache.

   The child sets every lock.  A thread that found heap_closed set may have had its lock for a moment when the memory was
   copied.  A child of vfork goes on during the copy, so the lock of its cache can be free in the copy although the lists
   are not right.  */
void mrun_heap_after_fork(int child) {
  HEAP_TEST(if (child) heap_test_forked = 1;)
#ifdef __x86_64__
  for (int i = 0; child && i < heap_owned; i++)
    heap_caches[i].lock = !heap_caches[i].free_in_child;
  __atomic_store_n(&heap_closed, 0, __ATOMIC_RELEASE);
#endif
  for (int i = HEAP_OWNED; i < HEAP_CACHES; i++) {
    if (heap_caches[i].free_in_child)
      cache_release(&heap_caches[i]);
    else if (child)
      heap_caches[i].lock = 1;
  }
}

#ifdef HEAP_CHECK
/* Checks the free blocks of a list and marks them with BLK_ALIGNED (MARK), which a free block does not have, to find
   one that is on two lists; returns their number.  */
static size_t check_list(struct blk* b, size_t sz, int mark) {
  size_t n = 0;

  for (; b; b = b->next, n++) {
    if (blk_cap(b) != sz || !(b->size & BLK_FREE) || !!(b->size & BLK_ALIGNED) == mark)
      abort();
    b->size ^= BLK_ALIGNED;
  }
  return n;
}

/* The free blocks above HEAP_CARVE: each is in its class and in the list for its age, those without pages are the last
   ones of their class, and the totals are right. */
static void check_big(void) {
  size_t count[2] = {0}, bytes[2] = {0}, sz;

  for (size_t want = HEAP_CARVE + 1; want <= HEAP_BIG; want = sz + 1) {
    int i = heap_bin(want, &sz), purged = 0;
    struct blk* last = 0;

    for (struct blk* b = heap_bins[i]; b; last = b, b = b->next) {
      if (((struct big*)b)->prev != (struct big*)last || purged > !!(b->size & BLK_PURGED))
        abort();
      purged = !!(b->size & BLK_PURGED);
      count[purged]++;
      bytes[purged] += sz;
    }
    if (heap_tails[i] != last)
      abort();
  }
  if (bytes[0] != heap_dirty || bytes[0] + bytes[1] != heap_cached)
    abort();
  for (int purged = 0; purged < 2; purged++) {
    struct big* last = 0;

    for (struct big* b = heap_ages[purged].oldest; b; last = b, b = b->newer) {
      if (b->older != last || !!(b->h.size & BLK_PURGED) != purged || !count[purged]--)
        abort();
      bytes[purged] -= blk_cap(&b->h);
    }
    if (heap_ages[purged].newest != last || count[purged] || bytes[purged])
      abort();
  }
}

/* No other thread may use the heap meanwhile. A cache that is locked then is one that fork left to a child. */
static void heap_check(size_t in_use) {
  size_t n = 0, sz, locked = 0, held[HEAP_CACHES] = {0};

  check_big();
  for (int mark = 1; mark >= 0; mark--) {
    n = 0;
    for (size_t want = 1; want <= HEAP_BIG; want = sz + 1) {
      int i = heap_bin(want, &sz);

      n += check_list(heap_bins[i], sz, mark);
      for (struct blk *l = sz <= HEAP_CARVE ? heap_lists[i] : 0, *next; l; l = next) {
        next = list_next(l);
        list_link(l, 0);
        size_t k = check_list(l, sz, mark);

        list_link(l, next);
        if (k > cache_batch(sz))
          abort();
        n += k;
      }
      for (int c = 0; sz <= HEAP_CARVE && c < HEAP_CACHES; c++) {
        if (heap_caches[c].lock) {
          locked += mark ? heap_caches[c].bins[i].n : 0;
          continue;
        }

        size_t k = check_list(heap_caches[c].bins[i].first, sz, mark);

        if (k != heap_caches[c].bins[i].n)
          abort();
        n += k;
        held[c] += mark ? k * (sz + sizeof(struct blk)) : 0;
      }
    }
  }
  for (int c = 0; c < HEAP_CACHES; c++)
    if (!heap_caches[c].lock && (held[c] != heap_caches[c].held || held[c] > HEAP_KEEP))
      abort();
  n = heap_test_blocks - n - in_use;
  if (n != heap_test_lost && !heap_test_forked)
    abort();
  heap_test_lost = n;
  heap_test_locked = locked;
  heap_test_forked = 0;
}
#endif

/* Layout of malloc_statistics_t of <malloc/malloc.h>; the zone is ignored.  The
   emulator has no memory beyond the blocks, so size_allocated is the maximum of
   size_in_use.  Without locks: the totals are exact while no other thread
   allocates or frees, otherwise a sum can be off, even below 0.  Such a sum
   does not become the maximum of later calls: heap_in_use_max only takes it if
   no counter has changed when they are read a second time.  */
struct mrun_malloc_statistics {
  unsigned blocks_in_use;
  size_t size_in_use, max_size_in_use, size_allocated;
};

void malloc_zone_statistics(void* zone, struct mrun_malloc_statistics* st) {
  size_t blocks = count_get(&heap_blocks), bytes = 0, max, seen[HEAP_CACHES + 1];
  int same = 1;

  (void)zone;
  for (int i = 0; i <= HEAP_CACHES; i++) {
    seen[i] = count_get(i ? &heap_caches[i - 1].bytes : &heap_in_use);
    bytes += seen[i];
    if (i)
      blocks += count_get(&heap_caches[i - 1].blocks);
  }
  __atomic_thread_fence(__ATOMIC_ACQUIRE);
  for (int i = 0; i <= HEAP_CACHES; i++)
    same &= seen[i] == count_get(i ? &heap_caches[i - 1].bytes : &heap_in_use);
  HEAP_TEST(heap_check(blocks);)

  if ((intptr_t)blocks < 0 || (intptr_t)bytes < 0)
    blocks = bytes = 0;
  if (same)
    heap_note_max(bytes);
  max = count_get(&heap_in_use_max);
  st->blocks_in_use = (unsigned)blocks;
  st->size_in_use = bytes;
  st->max_size_in_use = st->size_allocated = max > bytes ? max : bytes;
}

/* A block of its own mapping holds zeros the first time.  heap_alloc notes that for calloc, which calls malloc, as a
   static program can define malloc alone.  Several threads can have the same field, but no block is found there that was
   used before: heap_alloc writes it before it returns the block, and after the block was freed, whoever gets it writes 0
   or another block first.  Purged blocks are cleared: the loader may have kept their pages.  */
static int is_fresh(const void* p) {
  return __atomic_load_n(&heap_caches[mrun_tself() % HEAP_CACHES].fresh, __ATOMIC_RELAXED) == (const struct blk*)p - 1;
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

  if (p && n > HEAP_CARVE && is_fresh(p)) {
    HEAP_TEST(for (size_t i = 0; i < n; i++) if (((char*)p)[i]) abort();)
    return p;
  }
  if (p)
    memset(p, 0, n);
  return p;
}

/* The usable size of a block of malloc, 0 for a pointer that malloc did not return (malloc_size, libc/malloc/malloc-zone.c,
   asks the other zones then), and the size that a request of n bytes gets. */
size_t mrun_heap_size(const void* p) {
  uintptr_t a = (uintptr_t)p;
  uintptr_t lo = __atomic_load_n(&heap_lo, __ATOMIC_RELAXED), hi = __atomic_load_n(&heap_hi, __ATOMIC_RELAXED);

  if (!p || (a & 15) || a < lo + sizeof(struct blk) || a >= hi)
    return 0;

  const struct blk *b = (const struct blk*)p - 1, *head = b;

  if (b->size & BLK_ALIGNED)
    b = b->next;
  if ((uintptr_t)b < lo || (uintptr_t)b >= hi || b->next != (struct blk*)((uintptr_t)b ^ BLK_MAGIC))
    return 0;
  return blk_usable(head);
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
#ifdef __LP64__
  /* malloc_size reports less than the capacity above HEAP_DARWIN_SMALL. A buffer that grows is copied once per capacity
     then, not once per page. */
  if ((b->size & (BLK_REQ | BLK_ALIGNED)) == BLK_REQ && blk_cap(b) >= n) {
    blk_use(b, blk_cap(b), n);
    return p;
  }
#endif
  q = malloc(n);

  if (!q)
    return 0;
  memcpy(q, p, blk_usable(b));
  free(p);
  return q;
}
