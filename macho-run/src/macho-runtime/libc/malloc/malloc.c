/* The heap of the C library.
   tools/split-libc.py cuts one unit per global function out of this file. */
#include "../libc-shared.h"

/* Size classes with one free list each, no coalescing.  Small blocks are
   cut from 1 MiB chunks.  Blocks above HEAP_CARVE get their own mmap and stay
   mapped on their free list for reuse (up to HEAP_CACHE_MAX bytes): a fresh
   mapping costs a page fault per page and a memfd in the loader.  Free blocks
   keep their pages up to HEAP_DIRTY_MAX bytes in total, plus HEAP_DIRTY_THREAD
   per thread; further ones give them back with mrun_discard (BLK_PURGED) and
   stay mapped.  The largest number of threads that free has seen counts
   (heap_threads): a program that starts one group of threads after another
   needs the pages again.  Blocks above HEAP_BIG are mapped and unmapped for
   each call.  heap_lock protects the lists and the counters.

   Threads that allocate at the same time would wait for heap_lock most of the
   time, so the blocks up to HEAP_CARVE go through caches (heap_caches), which
   exchange several blocks at once with the heap.  Any free block may lie in
   any cache or in the heap.  A cache keeps at most HEAP_KEEP bytes in all
   classes together.

   The operations are separate: heap_get gives a free block, the caches
   move free blocks (BLK_FREE set, the plain capacity in size, next links the
   list), and blk_use makes one a block in use, which is counted once.  */

/* Locks the cache for this thread; NULL if it is locked already.  Two threads can have the same cache, so each cache has
   a lock.  Nobody waits for it: the caller uses the heap instead.  A thread that is suspended while it holds a cache
   therefore blocks neither the others nor fork.  The holder does not wait either: no heap_lock, no call of the loader
   and no callback until cache_release.  */
static struct heap_cache* cache_try(void) {
  struct heap_cache* h = &heap_caches[mrun_tself() % HEAP_CACHES];
  int c = 0;

  if (!__atomic_compare_exchange_n(&h->lock, &c, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
    return 0;
  HEAP_TEST(void (*test)(void) = __atomic_load_n(&heap_test_held, __ATOMIC_ACQUIRE); if (test) test();)
  return h;
}

static void cache_release(struct heap_cache* h) {
  __atomic_store_n(&h->lock, 0, __ATOMIC_RELEASE);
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

    heap_in_caches += now - h->counted;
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

/* Takes a free block of capacity sz off the list of bin I. */
static struct blk* heap_pop(int i, size_t sz) {
  struct blk* b = heap_bins[i];

  if (!b)
    return 0;
  heap_bins[i] = b->next;
  if (sz > HEAP_CARVE) {
    if (!b->next)
      heap_tails[i] = 0;
    heap_cached -= sz;
    if (!(b->size & BLK_PURGED))
      heap_dirty -= sz;
  }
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

  char* c = heap_map(HEAP_CHUNK);

  if (!c)
    return 0;
  heap_cur = c;
  heap_end = c + HEAP_CHUNK;
  return heap_cut(sz);
}

/* Puts the N blocks from FIRST to LAST, BYTES with their headers, into bin I of the locked cache H. */
static void cache_put(struct heap_cache* h, int i, struct blk* first, struct blk* last, size_t n, size_t bytes) {
  last->next = h->bins[i].first;
  h->bins[i].first = first;
  h->bins[i].n += n;
  h->held += bytes;
}

/* cache_put with BYTES that would exceed HEAP_KEEP.  Before, the older half of each class leaves the cache: the blocks
   freed last are still in the cache of the CPU.  At most half of the bytes stay.  Releases the cache.  */
static __attribute__((noinline)) void cache_put_full(struct heap_cache* h, int i, struct blk* first, struct blk* last,
                                                     size_t n, size_t bytes) {
  struct blk *rest[HEAP_CACHE_BINS], *end[HEAP_CACHE_BINS];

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

  for (int k = 0; k < HEAP_CACHE_BINS; k++)
    for (struct blk* b = rest[k]; b; b = b->next)
      end[k] = b;
  mrun_lock(&heap_lock);
  for (int k = 0; k < HEAP_CACHE_BINS; k++)
    if (rest[k]) {
      end[k]->next = heap_bins[k];
      heap_bins[k] = rest[k];
    }
  heap_account(h, 0, 0);
  mrun_unlock(&heap_lock);
}

/* The number of blocks of capacity sz that a cache takes from the heap at once, with the one for the caller. */
static size_t cache_batch(size_t sz) {
  size_t n = HEAP_BATCH_BYTES / (sz + sizeof(struct blk));

  return n > HEAP_BATCH ? HEAP_BATCH : n;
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

  mrun_lock(&heap_lock);
  last->next = heap_bins[i];
  heap_bins[i] = first;
  mrun_unlock(&heap_lock);
}

/* A block of the heap for a request of n bytes.  With a cache H, which had no block of the class, some more go there,
   but no chunk is mapped for them.  The cache is not locked meanwhile, so another thread may have filled it.  */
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

  mrun_lock(&heap_lock);
  b = n > HEAP_BIG ? heap_map(sz + sizeof *b) : heap_get(i, sz);
  if (b) {
    HEAP_TEST(if (sz > HEAP_CARVE && !(b->size & BLK_FREE)) heap_test_blocks++;)
    heap_account(h, 1, sz);
  }
  if (b && h) {
    size_t most = cache_batch(sz);

    for (count = 1; count < most && (next = heap_pop(i, sz)); count++)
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

/* Aborts when P is free already, unless two threads free it at the same moment. */
void free(void* p) {
  struct blk* b;
  size_t sz, c;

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
  mrun_lock(&heap_lock);
  b->size = sz | BLK_FREE;
  heap_account(0, (size_t)-1, -sz);

  if (sz > HEAP_BIG || (sz > HEAP_CARVE && heap_cached + sz > HEAP_CACHE_MAX)) {
    HEAP_TEST(heap_test_blocks--;)
    mrun_unlock(&heap_lock);
    munmap(b, sz + sizeof *b);
    return;
  }

  if (sz > HEAP_CARVE) {
    unsigned threads = __atomic_load_n(&mrun_threads, __ATOMIC_RELAXED);

    if (heap_threads < threads)
      heap_threads = threads;
    heap_cached += sz;
    /* No more than HEAP_CACHE_MAX is kept at all.  126 threads would make the limit 0 in 32 bits. */
    size_t limit = HEAP_CACHE_MAX;

    if (heap_threads < (HEAP_CACHE_MAX - HEAP_DIRTY_MAX) / HEAP_DIRTY_THREAD)
      limit = HEAP_DIRTY_MAX + (size_t)heap_threads * HEAP_DIRTY_THREAD;
    if (heap_dirty + sz > limit) {
      /* The pages from the first boundary after the header to the last one before the end. */
      uintptr_t lo = ((uintptr_t)b + sizeof *b + HEAP_PURGE_ALIGN - 1) & ~(uintptr_t)(HEAP_PURGE_ALIGN - 1);
      uintptr_t hi = ((uintptr_t)b + sizeof *b + sz) & ~(uintptr_t)(HEAP_PURGE_ALIGN - 1);

      /* The block is on no list until it is purged.  With --native, the
         purge is a call of the loader (about 1 ms for 1 to 16 MB); under the
         lock it made the other threads wait.  */
      mrun_unlock(&heap_lock);
      if (hi > lo)
        mrun_discard((void*)lo, hi - lo);
      mrun_lock(&heap_lock);
      b->size |= BLK_PURGED;
      /* At the end, so that malloc takes the blocks that have pages first. */
      int i = heap_bin(sz, &c);
      b->next = 0;
      if (heap_tails[i])
        heap_tails[i]->next = b;
      else
        heap_bins[i] = b;
      heap_tails[i] = b;
      mrun_unlock(&heap_lock);
      return;
    }
    heap_dirty += sz;
  }
  int i = heap_bin(sz, &c);
  if (sz > HEAP_CARVE && !heap_bins[i])
    heap_tails[i] = b;
  b->next = heap_bins[i];
  heap_bins[i] = b;
  mrun_unlock(&heap_lock);
}

/* fork: a thread that holds a cache does not exist in the child.  This takes all caches that are free, after the locks
   of the C library, so that fork waits for nothing while it holds them.  The result has a bit for each cache it got. */
uint64_t mrun_heap_fork(void) {
  uint64_t held = 0;

  for (int i = 0; i < HEAP_CACHES; i++) {
    int c = 0;

    if (__atomic_compare_exchange_n(&heap_caches[i].lock, &c, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
      held |= (uint64_t)1 << i;
  }
  return held;
}

/* In both processes, with the locks of the C library held: no call of a function that the program can replace, such as
   memset.  A cache that fork did not get stays locked in the child, as its lists may be half changed.  If its holder was
   another thread, the child uses the heap instead and the free blocks of the cache are lost there.  If fork was called
   by a signal handler that interrupted the holder, the holder goes on after the handler and releases the cache.  */
void mrun_heap_after_fork(uint64_t held, int child) {
  (void)child;
  HEAP_TEST(if (child) heap_test_forked = 1;)
  for (int i = 0; i < HEAP_CACHES; i++) {
    if (held >> i & 1)
      cache_release(&heap_caches[i]);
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

/* No other thread may use the heap meanwhile. A cache that is locked then is one that fork left to a child. */
static void heap_check(size_t in_use) {
  size_t n = 0, sz, locked = 0, held[HEAP_CACHES] = {0};

  for (int mark = 1; mark >= 0; mark--) {
    n = 0;
    for (size_t want = 1; want <= HEAP_BIG; want = sz + 1) {
      int i = heap_bin(want, &sz);

      n += check_list(heap_bins[i], sz, mark);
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
