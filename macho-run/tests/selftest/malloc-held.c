// The caches of malloc when a thread stops while it holds one, and when no memory can be mapped. Built with the
// HEAP_CHECK objects of the runtime (heapcheck/), which have the hooks below; malloc_zone_statistics checks all lists
// there and aborts when a block is neither free nor in use.
#include <errno.h>
#include <mach/mach.h>
#include <setjmp.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#include "malloc-test.h"
#include "watchos-processes.h"

// The headers of watchOS mark these as unavailable, but the C library has them.
kern_return_t suspend_thread(thread_act_t) __asm__("_thread_suspend");
kern_return_t resume_thread(thread_act_t) __asm__("_thread_resume");

extern void (*heap_test_held)(void); // called by a thread that holds a cache
extern void (*heap_test_closed)(void); // called by fork while no thread may take a cache
extern int heap_test_no_memory;      // mmap of the heap fails
extern size_t heap_test_lost;        // blocks that are neither free nor in use
extern int heap_test_forked;         // the next count of them may differ
extern size_t heap_test_locked;      // free blocks in caches that stay locked
extern size_t heap_dirty;            // bytes of free blocks above 128 KB that have pages
extern char *heap_cur, *heap_end;    // the rest of the chunk
extern size_t heap_cached;           // and of all of them
extern size_t heap_large;            // bytes of blocks above 128 KB in use
extern unsigned long long heap_period; // start of the period that heap_peak[0] is for
extern size_t heap_test_blocks;      // blocks that the heap has mapped

static pthread_t holder;
static int held, go_on;

/* The memset of the program, also for the C library. It allocates while NOISY is set: fork must not call it. */
static int noisy;
static int counting; /* while there is one thread */
static size_t cleared; /* bytes */
#undef memset
__attribute__((no_builtin)) void* memset(void* d, int c, size_t n) {
  if (noisy) {
    noisy = 0;
    release(alloc(2048));
    noisy = 1;
  }
  if (counting)
    cleared += n;
  for (size_t i = 0; i < n; i++)
    ((unsigned char*)d)[i] = (unsigned char)c;
  return d;
}

/* The first call in the thread HOLDER stops there. */
static void hold(void) {
  if (!pthread_equal(pthread_self(), holder) || held)
    return;
  SET(held, 1);
  while (!GET(go_on))
    sched_yield();
}

static void* hold_a_cache(void* arg) {
  void* p[20];

  for (int k = 0; k < 20; k++)
    p[k] = alloc(100);
  for (int k = 0; k < 20; k++)
    release(p[k]);
  holder = pthread_self();
  SET(heap_test_held, hold);
  void* q = alloc(100);
  SET(heap_test_held, NULL);
  release(q);
  return arg;
}

static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static void* parked(void* arg) {
  pthread_mutex_lock(&gate);
  pthread_mutex_unlock(&gate);
  return arg;
}

/* Starts F in the thread with the number ID. The threads before it get all lower numbers that are free. */
static pthread_t start_as(unsigned id, void* (*f)(void*)) {
  pthread_t t[130], r;
  int n = 0;

  pthread_mutex_lock(&gate);
  do {
    CHECK(n < 130 && pthread_create(&t[n], NULL, parked, NULL) == 0);
  } while (pthread_mach_thread_np(t[n++]) != id - 1);
  CHECK(pthread_create(&r, NULL, f, NULL) == 0 && pthread_mach_thread_np(r) == id);
  pthread_mutex_unlock(&gate);
  for (int i = 0; i < n; i++)
    CHECK(pthread_join(t[i], NULL) == 0);
  return r;
}

static int owned; /* the threads below 64 have a cache for themselves */

/* Threads whose numbers are equal modulo 64 have the same cache: 1 and 65, or 65 and 129 if thread 1 has its own. */
static pthread_t start_with_same_cache(void* (*f)(void*)) {
  CHECK(pthread_mach_thread_np(pthread_self()) == (owned ? 65 : 1));
  return start_as(owned ? 129 : 65, f);
}

/* Allocates and frees; every block is intact. */
static void use(unsigned id) {
  unsigned x = id + 1;
  void* p[50] = {0};
  size_t n[50];

  for (int i = 0; i < 5000; i++) {
    unsigned k = next_random(&x) % 50;

    if (p[k]) {
      CHECK(intact(p[k], n[k], id));
      release(p[k]);
    }
    n[k] = 1 + next_random(&x) % (i % 64 ? 1200 : 9000);
    p[k] = fill(alloc(n[k]), n[k], id);
  }
  for (int k = 0; k < 50; k++)
    release(p[k]);
}

/* Whether this thread gets its cache. */
static int cached(void) {
  held = 0;
  SET(go_on, 1);
  holder = pthread_self();
  SET(heap_test_held, hold);
  release(alloc(100));
  SET(heap_test_held, NULL);
  return held;
}

static void* use_as_thread(void* arg) {
  use(20);
  return arg;
}

static void reap(pid_t pid) {
  int st;

  CHECK(pid > 0 && waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);
}

static pid_t noisy_fork(void) {
  noisy = 1;
  pid_t pid = fork();
  noisy = 0;
  return pid;
}

/* The child of a fork that did not get the cache of the main thread: it uses the heap, also in new threads and in a
   child of its own. BEFORE is from the parent at the time of the fork. */
static void without_cache(malloc_statistics_t before, int depth) {
  malloc_statistics_t st = heap_statistics();
  size_t lost = heap_test_lost;
  pthread_t t[130];
  const int n = owned ? 130 : 70; /* one of them has a number that selects the cache as well */

  /* exactly what was in the cache, 20 blocks of 100 bytes and more */
  CHECK(lost == heap_test_locked && lost >= 20);
  CHECK(st.blocks_in_use == before.blocks_in_use && st.size_in_use == before.size_in_use);
  CHECK(!cached());
  use(2);
  for (int i = 0; i < n; i++)
    CHECK(pthread_create(&t[i], NULL, use_as_thread, NULL) == 0);
  for (int i = 0; i < n; i++)
    CHECK(pthread_join(t[i], NULL) == 0);
  st = heap_statistics();
  CHECK(st.size_in_use == before.size_in_use && heap_test_lost == lost && heap_test_locked == lost);
  if (depth) {
    pid_t pid = noisy_fork();

    if (!pid)
      without_cache(st, depth - 1);
    reap(pid);
  }
  _exit(0);
}

/* While a thread holds the cache of this thread, or is suspended there, this thread allocates and forks without waiting.
   The parent loses nothing. */
static void held_cache(int suspend) {
  pthread_t t;

  heap_statistics();
  held = go_on = 0;
  t = start_with_same_cache(hold_a_cache);
  while (!GET(held))
    sched_yield();
  if (suspend)
    CHECK(suspend_thread(pthread_mach_thread_np(t)) == 0);

  use(1);
  heap_test_forked = 1; /* the blocks of the locked cache count as lost meanwhile */
  malloc_statistics_t before = heap_statistics();
  pid_t pid = noisy_fork();
  if (!pid)
    without_cache(before, 1);
  reap(pid);
  use(3);
  if (suspend)
    CHECK(resume_thread(pthread_mach_thread_np(t)) == 0);
  SET(go_on, 1);
  CHECK(pthread_join(t, NULL) == 0);
  heap_test_forked = 1;
  heap_statistics();
  CHECK(heap_test_lost == 0 && heap_test_locked == 0 && cached());
}

/* The holder of the cache releases it after fork has looked at it and before the memory is copied, as a child of vfork
   can: it uses the same memory and does not stop. The child must not use the cache, although its lock was free in the
   copy. */
static int released, copied;
static void* release_early(void* arg) {
  release(alloc(100));
  holder = pthread_self();
  SET(heap_test_held, hold);
  void* p = alloc(100);
  SET(released, 1);
  while (!GET(copied))
    sched_yield();
  release(p);
  return arg;
}

static void before_copy(void) {
  SET(heap_test_held, NULL);
  SET(go_on, 1);
  while (!GET(released))
    sched_yield();
}

static void released_cache(void) {
  pthread_t t;

  heap_statistics();
  held = go_on = 0;
  t = start_with_same_cache(release_early);
  while (!GET(held))
    sched_yield();
  heap_test_closed = before_copy;
  pid_t pid = noisy_fork();
  heap_test_closed = NULL;
  if (!pid) {
    CHECK(!cached());
    use(4);
    heap_statistics();
    CHECK(heap_test_lost && heap_test_lost == heap_test_locked);
    _exit(0);
  }
  SET(copied, 1);
  reap(pid);
  CHECK(pthread_join(t, NULL) == 0);
  heap_statistics();
  CHECK(heap_test_lost == 0 && cached());
}

static void* held_caches(void* arg) {
  held_cache(0);
  held_cache(1);
  released_cache();
  return arg;
}

static void* no_cache(void* arg) {
  CHECK(!cached());
  use(30);
  return arg;
}

static void* a_cache(void* arg) {
  CHECK(cached());
  use(31);
  return arg;
}

static void expect_caches(void* (*of_2)(void*), void* (*of_3)(void*)) {
  pthread_t t[2];

  pthread_mutex_lock(&gate);
  CHECK(pthread_create(&t[0], NULL, parked, NULL) == 0 && pthread_mach_thread_np(t[0]) == 2);
  CHECK(pthread_create(&t[1], NULL, of_3, NULL) == 0 && pthread_join(t[1], NULL) == 0);
  pthread_mutex_unlock(&gate);
  CHECK(pthread_join(t[0], NULL) == 0);
  CHECK(pthread_create(&t[0], NULL, of_2, NULL) == 0 && pthread_join(t[0], NULL) == 0);
}

/* Thread 2 holds its own cache, or is suspended there, during a fork. The child has lost this cache and no other. */
static void held_own_cache(int suspend) {
  pthread_t t;

  heap_statistics();
  held = go_on = 0;
  CHECK(pthread_create(&t, NULL, hold_a_cache, NULL) == 0 && pthread_mach_thread_np(t) == 2);
  while (!GET(held))
    sched_yield();
  if (suspend)
    CHECK(suspend_thread(pthread_mach_thread_np(t)) == 0);

  use(1);
  pid_t pid = noisy_fork();
  if (!pid) {
    heap_statistics();
    CHECK(heap_test_lost == heap_test_locked && heap_test_lost >= 20 && cached());
    expect_caches(no_cache, a_cache);
    use(2);
    heap_statistics();
    _exit(0);
  }
  reap(pid);
  if (suspend)
    CHECK(resume_thread(pthread_mach_thread_np(t)) == 0);
  SET(go_on, 1);
  CHECK(pthread_join(t, NULL) == 0);
  heap_test_forked = 1;
  heap_statistics();
  CHECK(heap_test_lost == 0 && heap_test_locked == 0 && cached());
  expect_caches(a_cache, a_cache);
}

#ifdef __x86_64__
extern volatile int heap_closed;
extern long (*mrun_direct_barrier)(long);

/* A thread that calls malloc while fork has the caches uses the heap, where it waits until the fork is over. */
static int ready, trying, allocated;
static void* try_to_allocate(void* arg) {
  release(alloc(100));
  SET(ready, 1);
  while (!GET(heap_closed))
    ;
  SET(trying, 1);
  release(alloc(100));
  SET(allocated, 1);
  return arg;
}

static void nobody_has_a_cache(void) {
  held = go_on = 0;
  SET(heap_test_held, hold);
  while (!GET(trying))
    sched_yield();
  usleep(20000);
  CHECK(!GET(held) && !GET(allocated));
  SET(heap_test_held, NULL);
}

static void closed_caches(void) {
  CHECK(pthread_create(&holder, NULL, try_to_allocate, NULL) == 0);
  /* The first allocation of the thread can wait for heap_lock, which fork holds while nobody_has_a_cache waits for the
     thread. */
  while (!GET(ready))
    sched_yield();
  heap_test_closed = nobody_has_a_cache;
  pid_t pid = noisy_fork();
  heap_test_closed = NULL;
  if (!pid) {
    CHECK(cached());
    expect_caches(a_cache, a_cache);
    heap_statistics();
    _exit(0);
  }
  CHECK(pthread_join(holder, NULL) == 0);
  reap(pid);
  CHECK(cached());
  heap_statistics();
  CHECK(heap_test_lost == 0);
}

static long no_barrier(long command) {
  return command ? -38 : 0;
}

/* Without the barrier, fork does not know what the other threads do: the child gives up all caches with an owner. */
static void failing_barrier(void) {
  long (*barrier)(long) = mrun_direct_barrier;

  mrun_direct_barrier = no_barrier;
  pid_t pid = noisy_fork();
  if (!pid) {
    CHECK(!cached());
    expect_caches(no_cache, no_cache);
    use(6);
    _exit(0);
  }
  reap(pid);
  mrun_direct_barrier = barrier;
  CHECK(cached());
  heap_statistics();
  CHECK(heap_test_lost == 0);
}
#endif

static pid_t inner;
static void fork_inside(void) {
  heap_test_held = NULL;
  inner = noisy_fork();
}

/* fork by the thread that holds the cache, as from a signal handler that interrupts malloc or free: the operation goes
   on in both processes and releases the cache. */
static void fork_by_holder(int in_free) {
  malloc_statistics_t before = heap_statistics();
  void* p = alloc(100);

  if (in_free) {
    heap_test_held = fork_inside;
    release(p);
  } else {
    release(p);
    heap_test_held = fork_inside;
    release(alloc(100));
  }
  CHECK(inner >= 0);

  malloc_statistics_t after = heap_statistics();
  CHECK(heap_test_lost == 0 && heap_test_locked == 0);
  CHECK(after.size_in_use == before.size_in_use && after.blocks_in_use == before.blocks_in_use);
  use(5);
  CHECK(cached());
  if (!inner)
    _exit(0);
  reap(inner);
}

/* Without memory, malloc gives out what the heap has, then NULL with ENOMEM, and works again afterwards. */
static void no_memory(void) {
  enum { FREE = 20 };
  static const size_t requests[] = {16, 500, 1024, 1040, 100000, 200000, (size_t)3 << 20};
  static void* p[80000];
  malloc_statistics_t before = heap_statistics();

  for (unsigned i = 0; i < sizeof requests / sizeof *requests; i++) {
    size_t n = 0;

    for (int k = 0; k < FREE; k++)
      CHECK(p[k] = alloc(requests[i]));
    for (int k = 0; k < FREE; k++)
      release(p[k]);

    heap_test_no_memory = 1;
    errno = 0;
    while (n < 80000 && (p[n] = alloc(requests[i])))
      n++;
    CHECK(n >= FREE && n < 80000 && errno == ENOMEM);
    errno = 0;
    CHECK(!alloc_zero(1, requests[i]) && errno == ENOMEM);
    errno = 0;
    CHECK(!resize(p[0], 100 << 20) && errno == ENOMEM);
    CHECK(malloc_size(p[0]) == malloc_good_size(requests[i]));
    heap_statistics();
    heap_test_no_memory = 0;
    void* q = alloc(requests[i]);
    CHECK(q);
    release(q);
    while (n)
      release(p[--n]);
    heap_statistics();
  }
  CHECK(heap_statistics().size_in_use == before.size_in_use && heap_test_lost == 0);
}

/* calloc clears a block with a mapping of its own only if it was used before. */
static void clear_once(void) {
  enum { N = 3 << 20 };
  char *p, *q;

  counting = 1;
  p = alloc_zero(1, N);
  CHECK(p && cleared == 0);
  p[0] = p[N - 1] = 1;
  release(p);
  q = alloc_zero(1, N);
  CHECK(q == p && cleared == N && !q[0] && !q[N - 1]);
  p = alloc_zero(1, N);
  CHECK(p && cleared == N);
  release(p);
  release(q);
  counting = 0;
}

static size_t in_cache;
static void count_cached(void) {
  heap_test_held = NULL;
  heap_test_forked = 1; /* the blocks of the locked cache count as lost meanwhile */
  heap_statistics();
  in_cache = heap_test_locked;
}

/* The number of blocks in the cache of this thread. */
static size_t cached_blocks(void) {
  heap_test_held = count_cached;
  release(alloc(100));
  heap_test_forked = 1;
  heap_statistics();
  return in_cache;
}

/* A cache that has no block of a class takes a batch of up to 64 new blocks and 16 KB from the heap, with their headers.
   A block of up to 128 KB goes into the cache when it is freed, a larger one does not. */
static void batches(void) {
  static const struct {
    size_t size, batch;
  } c[] = {{160, 64}, {240, 64}, {496, 32}, {1008, 16}, {2048, 7}, {16384, 1}, {32768, 1}, {131072, 1}, {131073, 0}};

  release(alloc(100));
  for (unsigned i = 0; i < sizeof c / sizeof *c; i++) {
    size_t before = cached_blocks();
    void* p = alloc(c[i].size);

    CHECK(cached_blocks() == before + (c[i].batch ? c[i].batch - 1 : 0));
    release(p);
    CHECK(cached_blocks() == before + c[i].batch);
  }
}

/* A program that uses more than 16 MB gets batches of up to 256 blocks and 64 KB. */
static void larger_batches(void) {
  void* much = alloc(20 << 20);

  for (int i = 0; i < 2; i++) {
    size_t before = cached_blocks();
    void* p = alloc(i ? 752 : 224);

    CHECK(cached_blocks() == before + (i ? 84 : 255)); /* 65536 / 768 */
    release(p);
  }

  /* The next chunk has 4 MB in a 64-bit program, for huge pages. */
  if (sizeof(void*) == 8) {
    char *end = heap_end, *p = NULL, *next;

    for (; heap_end == end; p = next) {
      next = alloc(30000);
      *(char**)next = p;
    }
    CHECK(heap_end - heap_cur > 3 << 20 && (uintptr_t)heap_end % (2 << 20) == 0);
    for (; p; p = next) {
      next = *(char**)p;
      release(p);
    }
  }
  release(much);
}

static void* p_of_lists[4000];
static void* take_a_list(void* arg) {
  void* q[2];

  release(alloc(100)); /* the blocks of this class are in the cache then */
  for (int i = 0; i < 2; i++) {
    size_t before = cached_blocks();

    CHECK((q[i] = alloc(1008)));
    CHECK(cached_blocks() == before + 63); /* 65536 / 1024, less the one for the caller */
    for (int k = 0; k < 63; k++) { /* these are the other blocks of the list */
      void* p = alloc(1008);

      CHECK(p);
      *(void**)p = q[i];
      q[i] = p;
    }
    CHECK(cached_blocks() == before);
  }
  for (int i = 0; i < 2; i++)
    for (void *p = q[i], *next; p; p = next) {
      next = *(void**)p;
      release(p);
    }
  return arg;
}

/* A cache that is full gives lists of blocks to the heap, and another cache takes one as a whole, also while the program
   uses little memory. Freed blocks stay clear in all places, as a program that reads one expects. */
static void whole_lists(void) {
  enum { N = 4000 }; /* 4 MB: twice what a cache keeps */
  pthread_t t;

  for (int i = 0; i < N; i++)
    CHECK((p_of_lists[i] = fill(alloc(1008), 1008, 1)));
  for (int i = 0; i < N; i++)
    release(p_of_lists[i]);
  for (int i = 0; i < N; i++)
    for (int k = 0; k < 1008; k++)
      CHECK(!((char*)p_of_lists[i])[k]);
  heap_statistics();
  CHECK(pthread_create(&t, NULL, take_a_list, NULL) == 0 && pthread_join(t, NULL) == 0);
  heap_statistics();
  CHECK(heap_test_lost == 0);
}

static sigjmp_buf back;
static void on_signal(int s) {
  (void)s;
  siglongjmp(back, 1);
}

static int aborts(void* p) {
  if (sigsetjmp(back, 1))
    return 1;
  release(p);
  return 0;
}

/* Whether N can be the first word of the header of a block of malloc: the capacity of a class, and above 32768 bytes on
   64-bit targets also the size for malloc_size, in units of 16 bytes from bit 32 on, with bit 3 set. */
static int is_size(size_t n) {
#ifdef __LP64__
  if (n >> 32) {
    size_t cap = (unsigned)n & ~15u, use = (n >> 32) << 4;

    return (n & 15) == 8 && cap > 32768 && !(cap & (cap - 1)) && use > cap / 2 && use <= cap &&
           !(use & ((size_t)getpagesize() - 1));
  }
  if (n > 32768)
    return 0;
#endif
  return !(n & 15) && malloc_good_size(n) == n;
}

/* free with the heap checks finds a header that is damaged in one bit, unless it is the header of a block of another
   size then. */
static void damaged_headers(void) {
  static const size_t requests[] = {16, 112, 512, 1040, 20000, 32768, 40000, 131072, 200000, (size_t)3 << 20};
  enum { BITS = 8 * sizeof(size_t) };

  CHECK(signal(SIGABRT, on_signal) != SIG_ERR && signal(SIGSEGV, on_signal) != SIG_ERR);
  for (unsigned i = 0; i < sizeof requests / sizeof *requests; i++)
    for (int align = 16; align <= 4096; align += 4080) {
      void* p;
      CHECK(posix_memalign(&p, (size_t)align, requests[i]) == 0);
      size_t* header = (size_t*)((char*)p - 16);
      int own = header[0] & 2; /* a header for the alignment: no bit in it can change */

      CHECK(align == 4096 || !own);
      CHECK(own || is_size(header[0]));
      for (int bit = 0; bit < 2 * BITS; bit++) {
        header[bit / BITS] ^= (size_t)1 << bit % BITS;
        if ((own || bit >= BITS || !is_size(header[0])) && !aborts(p)) {
          fprintf(stderr, "size %zu, alignment %d: bit %d\n", requests[i], align, bit);
          CHECK(!"found");
        }
        header[bit / BITS] ^= (size_t)1 << bit % BITS;
      }
      CHECK(!aborts(p));
    }
  signal(SIGABRT, SIG_DFL);
  signal(SIGSEGV, SIG_DFL);
  heap_statistics();
}

/* Whether the free block at P has given back its pages. */
static int purged(const void* p) {
  return !!(*(const size_t*)((const char*)p - 16) & 4);
}

/* The next free that looks at the limit starts a new period. */
static void end_period(void) {
  heap_period -= 1000000000;
}

/* free gives back the pages of the oldest blocks when the free blocks have more than the program needed at most lately. */
static void oldest_first(void) {
  enum { N = 40, MB = 1 << 20, SIZE = 4 * MB };
  void* p[N];
  size_t in_use = heap_large;

  for (int round = 0; round < 3; round++) {
    /* All go at once and are needed again: they keep their pages. */
    for (int i = 0; i < N; i++)
      CHECK((p[i] = alloc(SIZE)));
    CHECK(heap_large == in_use + (size_t)N * SIZE);
    for (int i = 0; i < N; i++)
      release(p[i]);
    CHECK(heap_large == in_use);
    for (int i = 0; i < N; i++)
      CHECK(!purged(p[i]));
  }

  /* The program needs little now. The limit falls when the periods with the large use are over, and one call does not
     give back everything. */
  size_t before = heap_dirty;
  void* hot = alloc(SIZE);

  for (int i = 0; i < 10; i++) {
    end_period();
    release(hot);
    CHECK(!purged(hot));
    CHECK(alloc(SIZE) == hot);
    CHECK(i || heap_dirty == before - SIZE); /* the large use was in the period before */
  }
  release(hot);
  heap_statistics();
  CHECK(heap_dirty <= 64 * MB && heap_dirty > 64 * MB - SIZE);
  CHECK(hot == p[N - 1]);
  for (int i = 0; i < N; i++)
    CHECK(purged(p[i]) == (i < N - 16));

  /* Blocks with pages come first, the one that was freed last before the others. */
  for (int i = N - 1; i >= N - 16; i--)
    CHECK(alloc(SIZE) == p[i]);
  for (int i = 0; i < N - 16; i++)
    CHECK(alloc(SIZE) == p[i]);
  for (int i = 0; i < N; i++)
    release(p[i]);
}

/* The mapping of a free block gives back all pages behind the first one: without the last, the kernel keeps a whole huge
   page. */
static void whole_mapping(void) {
  enum { N = 24, MB = 1 << 20, SIZE = 4 * MB };
  char* p[N];

  for (int i = 0; i < N; i++) {
    CHECK((p[i] = alloc(SIZE)));
    memset(p[i] + SIZE - 16, 1, 16);
  }
  for (int i = 0; i < N; i++)
    release(p[i]);
  for (int i = 0; i < 4; i++) {
    void* q = alloc(SIZE);
    end_period();
    release(q);
  }
  CHECK(purged(p[0]) && !purged(p[N - 1]));
  for (int k = SIZE - 16; k < SIZE; k++)
    CHECK(!p[0][k] && p[N - 1][k]);
}

static void one_call_is_short(void) {
  enum { N = 80, MB = 1 << 20, SIZE = 4 * MB };
  void* p[N];

  for (int i = 0; i < N; i++)
    CHECK((p[i] = alloc(SIZE)));
  for (int i = 0; i < N; i++)
    release(p[i]);
  void* q = alloc(SIZE);
  end_period();
  release(q);
  CHECK(alloc(SIZE) == q);
  end_period();
  size_t before = heap_dirty + SIZE;
  release(q);
  CHECK(heap_dirty == before - 17 * SIZE); /* 64 MB and the size of the block itself */
  heap_statistics();
}

/* The heap unmaps free blocks above 4 GB (256 MB in 32 bits), those without pages first. Nothing writes to them. */
static void mapped_limit(void) {
  enum { N = 6 };
  const size_t size = sizeof(size_t) == 8 ? (size_t)1 << 30 : (size_t)64 << 20;
  size_t before;
  void *p[N], *q[3];

  for (int i = 0; i < N; i++)
    CHECK((p[i] = alloc(size)));
  before = heap_test_blocks;
  for (int i = 0; i < N; i++)
    release(p[i]);
  CHECK(heap_cached <= 4 * size && heap_cached > 3 * size && heap_test_blocks <= before - 2);
  CHECK(!purged(p[N - 1]));

  while (heap_dirty >= size) {
    void* small = alloc(1 << 20);
    end_period();
    release(small);
  }
  CHECK(heap_cached > 3 * size);
  for (int i = 0; i < 3; i++)
    CHECK((q[i] = alloc(size / 2)));
  for (int i = 0; i < 3; i++)
    release(q[i]);
  CHECK(heap_cached <= 4 * size && !purged(q[0]) && !purged(q[1]) && !purged(q[2]));
  heap_statistics();
}

/* Several threads free large blocks above the limit, while others take them. */
static void* large_blocks(void* arg) {
  unsigned id = (unsigned)(uintptr_t)arg, x = id;
  size_t* p[8] = {0};

  for (int i = 0; i < 1500; i++) {
    unsigned k = next_random(&x) % 8;
    size_t n = ((size_t)200000 << next_random(&x) % 6) / sizeof(size_t);

    if (p[k]) {
      CHECK(p[k][0] == id + k && p[k][p[k][1]] == id + k);
      release(p[k]);
    }
    CHECK((p[k] = alloc(n * sizeof(size_t))));
    p[k][0] = p[k][n - 1] = id + k;
    p[k][1] = n - 1;
    if (i % 100 == 0 && id == 100)
      end_period();
  }
  for (int k = 0; k < 8; k++)
    release(p[k]);
  return NULL;
}

static void large_threads(void) {
  size_t in_use = heap_large;
  pthread_t t[6];

  for (unsigned i = 0; i < 6; i++)
    CHECK(pthread_create(&t[i], NULL, large_blocks, (void*)(uintptr_t)(i * 100 + 100)) == 0);
  for (unsigned i = 0; i < 6; i++)
    CHECK(pthread_join(t[i], NULL) == 0);
  heap_statistics();
  CHECK(heap_large == in_use && heap_test_lost == 0);
}

int main(void) {
  owned = own_caches();
  clear_once();
  oldest_first();
  whole_mapping();
  one_call_is_short();
  mapped_limit();
  large_threads();
  batches();
  larger_batches();
  whole_lists();
  damaged_headers();
  no_memory();
  if (owned) {
    pthread_t t = start_as(65, held_caches);

    CHECK(pthread_join(t, NULL) == 0);
    held_own_cache(0);
    held_own_cache(1);
#ifdef __x86_64__
    closed_caches();
    failing_barrier();
#endif
  } else {
    held_caches(NULL);
  }
  fork_by_holder(0);
  fork_by_holder(1);
  no_memory();
  puts("malloc-held: ok");
  return 0;
}
