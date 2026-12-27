// Blocks around 1024 bytes, where the steps of 16 bytes and the caches of malloc end, and around 1008, up to which free
// clears: sizes, reuse, aligned blocks, realloc, calloc, a double free, and the totals of malloc_zone_statistics.
#include <setjmp.h>
#include <signal.h>
#include "malloc-test.h"

static sigjmp_buf back;

static void on_abort(int s) {
  (void)s;
  siglongjmp(back, 1);
}

static int aborts(void* p) {
  if (sigsetjmp(back, 1))
    return 1;
  release(p);
  return 0;
}

static int is_zero(const char* volatile p, size_t n) {
  for (size_t i = 0; i < n; i++)
    if (p[i])
      return 0;
  return 1;
}

static void sizes(void) {
  static const size_t requests[] = {1, 16, 17, 992, 1007, 1008, 1009, 1024, 1025, 1040};

  for (unsigned i = 0; i < sizeof requests / sizeof *requests; i++) {
    size_t n = requests[i], usable;
    void* p[40];

    for (int k = 0; k < 40; k++) {
      p[k] = fill(alloc(n), n, (unsigned)k);
      usable = malloc_size(p[k]);
      CHECK(usable >= n && usable == malloc_good_size(n) && !((uintptr_t)p[k] & 15));
      if (n <= 1024)
        CHECK(usable == ((n + 15) & ~(size_t)15));
    }
    for (int k = 0; k < 40; k++)
      CHECK(intact(p[k], n, (unsigned)k));
    for (int k = 0; k < 40; k++) {
      release(p[k]);
      CHECK(malloc_size(p[k]) == 0);
    }

    /* the block that was freed last comes back, and calloc clears it */
    char* q = alloc(n);

    memset(q, 0xaa, malloc_size(q));
    release(q);
    char* again = alloc_zero(1, n);
    CHECK(again == q && is_zero(again, n));
    release(again);

    /* realloc within the block and out of it */
    q = fill(alloc(n), n, 7);
    usable = malloc_size(q);
    CHECK(resize(q, usable) == q && intact(q, n, 7));
    char *copy = alloc(n), *moved;
    memcpy(copy, q, n);
    moved = resize(q, usable + 1);
    CHECK(moved && moved != q && !memcmp(moved, copy, n));
    release(moved);
    release(copy);
  }
}

/* The request with the alignment decides which list the real block belongs to, not what malloc_size reports. */
static void aligned(void) {
  static const size_t aligns[] = {32, 64, 512, 1024, 4096};

  for (unsigned a = 0; a < sizeof aligns / sizeof *aligns; a++)
    for (size_t n = 16; n <= 1100; n += n < 900 ? 97 : 16) {
      void* p[20];

      for (int round = 0; round < 3; round++) {
        for (int k = 0; k < 20; k++) {
          CHECK(posix_memalign(&p[k], aligns[a], n) == 0);
          CHECK(!((uintptr_t)p[k] & (aligns[a] - 1)) && malloc_size(p[k]) >= n);
          fill(p[k], n, (unsigned)k);
        }
        for (int k = 0; k < 20; k++)
          CHECK(intact(p[k], n, (unsigned)k));
        for (int k = 0; k < 20; k++)
          release(p[k]);
      }
    }
}

/* malloc_size of an aligned block is the room from its address on: it can be filled without damage to the neighbors, and
   realloc agrees. Above 32768 bytes, malloc_size of a plain block is less than its capacity on 64-bit targets. */
static void aligned_room(void) {
  static const size_t aligns[] = {32, 256, 4096, 16384};
  static const size_t requests[] = {16, 100, 760, 1008, 1040, 5000, 40000, 200000};
  enum { N = 16 };

  for (unsigned a = 0; a < sizeof aligns / sizeof *aligns; a++)
    for (unsigned i = 0; i < sizeof requests / sizeof *requests; i++) {
      size_t n = requests[i], room[N];
      void* p[N];

      for (int k = 0; k < N; k++) {
        if (k % 2)
          p[k] = alloc(n);
        else
          CHECK(posix_memalign(&p[k], aligns[a], n) == 0);
        room[k] = malloc_size(p[k]);
        CHECK(p[k] && room[k] >= n && room[k] <= malloc_good_size(n + aligns[a]));
      }
      for (int k = 0; k < N; k++)
        for (int j = 0; j < N; j++) /* the other block has a header of 16 bytes */
          CHECK((uintptr_t)p[j] <= (uintptr_t)p[k] || (uintptr_t)p[k] + room[k] <= (uintptr_t)p[j] - 16);
      for (int k = 0; k < N; k++)
        fill(p[k], room[k], (unsigned)k);
      for (int k = 0; k < N; k++)
        CHECK(intact(p[k], room[k], (unsigned)k) && malloc_size(p[k]) == room[k]);
      for (int k = 0; k < N; k++) {
        unsigned char first = *(unsigned char*)p[k], last = ((unsigned char*)p[k])[room[k] - 1], *q;

        CHECK(resize(p[k], room[k]) == p[k]);
        q = resize(p[k], room[k] + 1);
        CHECK(q && malloc_size(q) > room[k] && q[0] == first && q[room[k] - 1] == last);
        CHECK(q != p[k] || (sizeof(void*) == 8 && room[k] > 32768)); /* see grow */
        p[k] = q;
      }
      for (int k = 0; k < N; k++)
        release(p[k]);
    }
}

/* Above 32768 bytes and up to 1 GB on 64-bit targets, a block has a power of two as its capacity, and malloc_size reports
   whole pages. realloc leaves a block where it is up to the capacity, but one with a separate header for its alignment
   moves when it outgrows malloc_size. The totals count the capacity. */
static void grow(void) {
  static const size_t requests[] = {32769, 40000, 65537, 100000, 200000, 1000000};

  if (sizeof(void*) != 8)
    return;
  for (unsigned i = 0; i < sizeof requests / sizeof *requests; i++) {
    size_t n = requests[i], capacity = 65536;
    malloc_statistics_t empty = heap_statistics(), st;

    while (capacity < n)
      capacity *= 2;

    char *p = alloc(n), *next = alloc(n), *q, *copy;
    fill(p, n, 1);
    fill(next, n, 2);
    st = heap_statistics();
    CHECK(st.size_in_use == empty.size_in_use + 2 * capacity);
    for (size_t want = n; want <= capacity; want += 4097) {
      CHECK(resize(p, want) == p && malloc_size(p) == malloc_good_size(want) && intact(p, n, 1));
      memset(p + n, 0xaa, malloc_size(p) - n);
    }
    CHECK(resize(p, capacity) == p && malloc_size(p) == capacity);
    memset(p + n, 0xaa, capacity - n);
    CHECK(intact(p, n, 1) && intact(next, n, 2));
    CHECK(heap_statistics().size_in_use == st.size_in_use && heap_statistics().blocks_in_use == st.blocks_in_use);

    copy = alloc(n);
    memcpy(copy, p, n);
    q = resize(p, capacity + 1);
    CHECK(q && q != p && malloc_size(q) > capacity && !memcmp(q, copy, n) && malloc_size(p) == 0);
    release(q);
    release(next);
    release(copy);

    void* a;
    CHECK(posix_memalign(&a, 65536, n) == 0);
    size_t room = malloc_size(a);
    memset(a, 0x55, room);
    q = resize(a, room + 1);
    CHECK(q && malloc_size(q) > room && q[0] == 0x55 && q[room - 1] == 0x55);
    release(q);
    st = heap_statistics();
    CHECK(st.size_in_use == empty.size_in_use && st.blocks_in_use == empty.blocks_in_use);
  }
}

/* calloc of blocks with a mapping of their own: new ones, used ones, ones whose pages went back because more than 64 MB
   were free, and above 1 GB ones that are unmapped by free. */
static void cleared(void) {
  static const size_t requests[] = {131072, 131073, 262144, 300000, (size_t)3 << 20, (size_t)30 << 20};
  enum { N = 5 };

  for (unsigned i = 0; i < sizeof requests / sizeof *requests; i++) {
    size_t n = requests[i];

    for (int round = 0; round < 4; round++) {
      char* p[N];

      for (int k = 0; k < N; k++) {
        CHECK(p[k] = alloc_zero(n / 16 + (n % 16 != 0), 16));
        for (size_t j = 0; j < n; j += 61)
          CHECK(!p[k][j]);
        CHECK(!p[k][n - 1] && malloc_size(p[k]) >= n);
        memset(p[k], 0xff, malloc_size(p[k]));
      }
      for (int k = 0; k < N; k++)
        release(p[k]);
      if (round == 1) { /* the next one takes a used block from malloc */
        p[0] = alloc(n);
        release(p[0]);
      }
    }
  }

  for (int round = 0; round < 3; round++) {
    size_t n = ((size_t)1 << 30) + 1;
    char* p = alloc_zero(1, n);

    if (!p) { /* a 32-bit target may not have the room */
      CHECK(sizeof(void*) == 4);
      break;
    }
    for (size_t j = 0; j < n; j += 50000017) {
      CHECK(!p[j]);
      p[j] = 1;
    }
    release(p);
  }
}

static void double_free(void) {
  static const size_t requests[] = {16, 64, 1008, 1024, 1040, 5000, 40000, 131072};

  CHECK(signal(SIGABRT, on_abort) != SIG_ERR);
  for (unsigned i = 0; i < sizeof requests / sizeof *requests; i++) {
    void* p[200];

    /* the first ones have reached the heap when the last ones are still in the cache */
    for (int k = 0; k < 200; k++)
      p[k] = alloc(requests[i]);
    for (int k = 0; k < 200; k++)
      release(p[k]);
    CHECK(aborts(p[199]) && aborts(p[0]) && aborts(p[100]));

    void* a;
    CHECK(posix_memalign(&a, 256, requests[i]) == 0);
    release(a);
    CHECK(aborts(a));

    void* q = alloc(requests[i]); /* the heap still works */
    CHECK(!aborts(q));
  }
  signal(SIGABRT, SIG_DFL);
}

/* Every class that goes through the caches, up to 128 KB: with the heap checks, malloc_zone_statistics compares the bytes
   in a cache with its limit, after the refill for one block of each class and after more blocks than fit are freed. */
static void classes(void) {
  enum { CLASSES = 200, MORE = 40 };
  static void *one[CLASSES], *more[CLASSES][MORE];
  size_t size[CLASSES];
  int n = 0;
  malloc_statistics_t before = heap_statistics(), st;

  for (size_t want = 1; want <= 131072; want = size[n++] + 1) {
    CHECK(n < CLASSES);
    size[n] = malloc_good_size(want);
    if (sizeof(void*) == 8 && want > 32768)
      size[n] = want <= 65536 ? 65536 : 131072;
  }
  CHECK(n == (sizeof(void*) == 8 ? 128 : 71));

  for (int round = 0; round < 3; round++) {
    size_t sum = 0;

    for (int i = 0; i < n; i++) {
      one[i] = alloc(size[i]);
      memset(one[i], i + 1, size[i]);
      sum += size[i];
    }
    st = heap_statistics();
    CHECK(st.size_in_use == before.size_in_use + sum && st.blocks_in_use == before.blocks_in_use + (unsigned)n);
    for (int i = 0; i < n; i++)
      for (int k = 0; k < (size[i] > 8192 ? 4 : MORE); k++) {
        more[i][k] = alloc(size[i]);
        memset(more[i][k], 0xee, size[i]);
      }
    for (int k = 0; k < MORE; k++) {
      for (int i = round & 1 ? n - 1 : 0; i >= 0 && i < n; i += round & 1 ? -1 : 1)
        if (size[i] <= 8192 || k < 4)
          release(more[i][k]);
      heap_statistics();
    }
    for (int i = 0; i < n; i++) {
      const unsigned char* p = one[i];

      CHECK(p[0] == i + 1 && p[size[i] / 2] == i + 1 && p[size[i] - 1] == i + 1);
      release(one[i]);
    }
    st = heap_statistics();
    CHECK(st.size_in_use == before.size_in_use && st.blocks_in_use == before.blocks_in_use);
  }
}

static void statistics(void) {
  void* p[30];
  malloc_statistics_t before = heap_statistics(), peak, after;

  for (int round = 0; round < 3; round++) {
    for (int k = 0; k < 30; k++)
      p[k] = alloc((size_t)(k % 3 ? 100 : 3000));
    size_t large = malloc_size(p[0]);

    peak = heap_statistics();
    CHECK(peak.blocks_in_use == before.blocks_in_use + 30);
    CHECK(peak.size_in_use == before.size_in_use + 20 * 112 + 10 * large);
    CHECK(peak.max_size_in_use >= peak.size_in_use && peak.size_allocated >= peak.size_in_use);
    for (int k = 0; k < 30; k++)
      release(p[k]);
    after = heap_statistics();
    CHECK(after.blocks_in_use == before.blocks_in_use && after.size_in_use == before.size_in_use);
    CHECK(after.max_size_in_use >= peak.max_size_in_use);
  }
}

/* A peak between two calls of malloc_zone_statistics: the maximum may be off by what a cache keeps, up to 2 MB. */
static void unseen_peak(void) {
  enum { BLOCKS = 8000, SIZE = 1008, SLACK = 1 << 21 };
  static void* p[BLOCKS];
  size_t before = heap_statistics().size_in_use, max;

  for (int k = 0; k < BLOCKS; k++)
    p[k] = alloc(SIZE);
  for (int k = 0; k < BLOCKS; k++)
    release(p[k]);
  max = heap_statistics().max_size_in_use;
  CHECK(max > before + BLOCKS * SIZE - SLACK && max < before + BLOCKS * SIZE + SLACK);
}

int main(void) {
  unseen_peak(); /* first: the larger blocks of the others would hide it */
  sizes();
  aligned();
  aligned_room();
  grow();
  double_free();
  statistics();
  classes();
  cleared();
  CHECK(heap_statistics().size_in_use < 100000);
  puts("malloc-blocks: ok");
  return 0;
}
