// Threads that use the same cache of malloc at the same time: their numbers are equal modulo 64. The main
// thread is only one of them if no thread has a cache for itself (SHARED_CACHES=1). Two of them run on stacks that are
// not their own (sigaltstack, makecontext). No block may have two owners. ROUNDS is the number of blocks
// that each of them allocates; some more have a mapping of their own.
#define _XOPEN_SOURCE 600
#define _DARWIN_C_SOURCE
#include <signal.h>
#include <ucontext.h>
#include "malloc-test.h"
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

// The headers of watchOS mark these as unavailable, but the C library has them.
int alt_stack(const stack_t*, stack_t*) __asm__("_sigaltstack");
int get_context(ucontext_t*) __asm__("_getcontext") __attribute__((returns_twice));
void make_context(ucontext_t*, void (*)(void), int, ...) __asm__("_makecontext");
int swap_context(ucontext_t*, const ucontext_t*) __asm__("_swapcontext") __attribute__((returns_twice));

#define LIVE 100
#define USERS 4 /* the main thread (1) and the threads 65, 129 and 193 */
#define PARKED 192

static long rounds;
static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static int ready, go;
static struct user {
  void* p[LIVE];
  size_t n[LIVE];
} users[USERS];
static char stacks[2][256 * 1024] __attribute__((aligned(16)));

/* The number that the C library uses for the thread. */
static unsigned thread_number(void) {
  return pthread_mach_thread_np(pthread_self());
}

static void use_heap(unsigned id) {
  struct user* u = &users[id];
  unsigned x = id * 2654435761u + 1;

  for (long i = 0; i < rounds; i++) {
    unsigned k = next_random(&x) % LIVE;

    if (u->p[k]) {
      CHECK(intact(u->p[k], u->n[k], id));
      release(u->p[k]);
    }
    /* few classes, so that the threads take from and give to the same lists */
    u->n[k] = 1 + next_random(&x) % 80 + (i % 32 ? 0 : 16384u << i / 32 % 3);
    u->p[k] = alloc(u->n[k]);
    CHECK(u->p[k]);
    fill(u->p[k], u->n[k], id);
  }
}

/* Blocks with a mapping of their own, new ones and used ones: calloc leaves out the clearing of a new one, and the note
   about it is shared as well. */
static void use_calloc(unsigned id) {
  unsigned x = id * 2654435761u + 1;
  char* p[3] = {0};
  size_t n[3];

  for (long i = 0; i < rounds / 50; i++) {
    unsigned k = next_random(&x) % 3;

    if (p[k])
      release(p[k]);
    n[k] = 131073 + next_random(&x) % 500000;
    if (next_random(&x) % 4)
      p[k] = alloc_zero(1, n[k]);
    else
      p[k] = memset(alloc(n[k]), 0, n[k]);
    CHECK(!p[k][n[k] - 1]);
    p[k][n[k] - 1] = (char)0xff;
    for (size_t j = 0; j < n[k] - 1; j += 509) {
      CHECK(!p[k][j]);
      p[k][j] = (char)0xff;
    }
  }
  for (int k = 0; k < 3; k++)
    release(p[k]);
}

static void wait_for_start(void) {
  __atomic_add_fetch(&ready, 1, __ATOMIC_SEQ_CST);
  while (!GET(go))
    sched_yield();
}

static void on_signal(int s) {
  char here;

  (void)s;
  CHECK(&here >= stacks[0] && &here < stacks[0] + sizeof stacks[0]);
  wait_for_start();
  use_heap(2);
  use_calloc(2);
}

static void signal_stack(void) {
  stack_t st;

  memset(&st, 0, sizeof st);
  st.ss_sp = stacks[0];
  st.ss_size = sizeof stacks[0];
  CHECK(alt_stack(&st, NULL) == 0);
  CHECK(pthread_kill(pthread_self(), SIGUSR1) == 0);
}

static void on_context(void) {
  char here;

  CHECK(&here >= stacks[1] && &here < stacks[1] + sizeof stacks[1]);
  wait_for_start();
  use_heap(3);
  use_calloc(3);
}

static void context_stack(void) {
  static ucontext_t mine, other;

  CHECK(get_context(&other) == 0);
  other.uc_stack.ss_sp = stacks[1];
  other.uc_stack.ss_size = sizeof stacks[1];
  other.uc_link = &mine;
  make_context(&other, on_context, 0);
  CHECK(swap_context(&mine, &other) == 0);
}

static void* same_cache(void* arg) {
  pthread_mutex_lock(&gate); /* parked until all numbers are given out */
  pthread_mutex_unlock(&gate);

  switch (thread_number()) {
    case 65:
      wait_for_start();
      use_heap(1);
      use_calloc(1);
      break;
    case 129:
      signal_stack();
      break;
    case 193:
      context_stack();
      break;
  }

  return arg;
}

static int by_address(const void* a, const void* b) {
  uintptr_t x = *(const uintptr_t*)a, y = *(const uintptr_t*)b;

  return (x > y) - (x < y);
}

int main(void) {
  static uintptr_t all[USERS * LIVE][2];
  pthread_t parked[PARKED];
  struct sigaction sa;
  size_t n = 0;

  own_caches();
  rounds = setting("ROUNDS", 20000);
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = on_signal;
  sa.sa_flags = SA_ONSTACK;
  CHECK(sigaction(SIGUSR1, &sa, NULL) == 0 && thread_number() == 1);

  pthread_mutex_lock(&gate);
  for (int i = 0; i < PARKED; i++)
    CHECK(pthread_create(&parked[i], NULL, same_cache, NULL) == 0);
  pthread_mutex_unlock(&gate);
  while (GET(ready) < USERS - 1)
    sched_yield();
  SET(go, 1);
  use_heap(0);
  use_calloc(0);
  for (int i = 0; i < PARKED; i++)
    pthread_join(parked[i], NULL);

  for (unsigned u = 0; u < USERS; u++)
    for (int k = 0; k < LIVE; k++)
      if (users[u].p[k]) {
        CHECK(intact(users[u].p[k], users[u].n[k], u));
        all[n][0] = (uintptr_t)users[u].p[k];
        all[n++][1] = users[u].n[k];
      }
  qsort(all, n, sizeof *all, by_address);
  for (size_t i = 1; i < n; i++)
    CHECK(all[i - 1][0] + all[i - 1][1] <= all[i][0]);
  for (size_t i = 0; i < n; i++)
    release((void*)all[i][0]);
  heap_statistics(); /* checks the lists in the test build of the heap */
  puts("malloc-collision: ok");
  return 0;
}
