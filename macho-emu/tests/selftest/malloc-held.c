// The caches of malloc when a thread stops while it holds one, and when no memory can be mapped. Built with the
// HEAP_CHECK objects of the runtime (heapcheck/), which have the hooks below; malloc_zone_statistics checks all lists
// there and aborts when a block is neither free nor in use.
#define _XOPEN_SOURCE 600
#define _DARWIN_C_SOURCE
#include <errno.h>
#include <mach/mach.h>
#include <sys/wait.h>
#include <ucontext.h>
#include <unistd.h>
#include "malloc-test.h"
#include "watchos-processes.h"
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

// The headers of watchOS mark these as unavailable, but the C library has them.
int get_context(ucontext_t*) __asm__("_getcontext") __attribute__((returns_twice));
void make_context(ucontext_t*, void (*)(void), int, ...) __asm__("_makecontext");
int swap_context(ucontext_t*, const ucontext_t*) __asm__("_swapcontext") __attribute__((returns_twice));
kern_return_t suspend_thread(thread_act_t) __asm__("_thread_suspend");
kern_return_t resume_thread(thread_act_t) __asm__("_thread_resume");

extern void (*heap_test_held)(void); // called by a thread that holds a cache
extern int heap_test_no_memory;      // mmap of the heap fails
extern size_t heap_test_lost;        // blocks that are neither free nor in use
extern int heap_test_forked;         // the next count of them may differ
extern size_t heap_test_locked;      // free blocks in caches that stay locked

static pthread_t holder;
static int held, go_on;

/* The memset of the program, also for the C library. It allocates while NOISY is set: fork must not call it. */
static int noisy;
#undef memset
__attribute__((no_builtin)) void* memset(void* d, int c, size_t n) {
  if (noisy) {
    noisy = 0;
    release(alloc(2048));
    noisy = 1;
  }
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

static void on_context(void) {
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
}

/* On a stack that the C library does not know, so that the thread uses the cache of the main thread. */
static void* hold_a_cache(void* arg) {
  static char stack[128 * 1024] __attribute__((aligned(16)));
  static ucontext_t mine, other;

  CHECK(get_context(&other) == 0);
  other.uc_stack.ss_sp = stack;
  other.uc_stack.ss_size = sizeof stack;
  other.uc_link = &mine;
  make_context(&other, on_context, 0);
  CHECK(swap_context(&mine, &other) == 0);
  return arg;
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
    n[k] = 1 + next_random(&x) % 1200;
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
  pthread_t t[70];

  /* exactly what was in the cache, 20 blocks of 100 bytes and more */
  CHECK(lost == heap_test_locked && lost >= 20);
  CHECK(st.blocks_in_use == before.blocks_in_use && st.size_in_use == before.size_in_use);
  CHECK(!cached());
  use(2);
  for (int i = 0; i < 70; i++) /* one of them has a number that selects the cache as well */
    CHECK(pthread_create(&t[i], NULL, use_as_thread, NULL) == 0);
  for (int i = 0; i < 70; i++)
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

/* While a thread holds the cache of the main thread, or is suspended there, the main thread allocates and forks without
   waiting. The parent loses nothing. */
static void held_cache(int suspend) {
  pthread_t t;

  heap_statistics();
  held = go_on = 0;
  CHECK(pthread_create(&t, NULL, hold_a_cache, NULL) == 0);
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

int main(void) {
  no_memory();
  held_cache(0);
  held_cache(1);
  fork_by_holder(0);
  fork_by_holder(1);
  no_memory();
  puts("malloc-held: ok");
  return 0;
}
