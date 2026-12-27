// Threads that do nothing but make one short call after another (read the clock, yield, wake), so that they are mostly
// inside of it: thread_suspend and fork still reach them, a signal does as soon as they do something else, and no call
// changes a register that it has to keep.
// The numbers are printed with VERBOSE=1. ROUNDS sets the rounds per call.
#include <mach/mach.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define CHECK(cond)                                                               \
  do {                                                                            \
    if (!(cond)) {                                                                \
      fprintf(stderr, "thread-frequent-calls: line %d: %s\n", __LINE__, #cond);   \
      _exit(1);                                                                   \
    }                                                                             \
  } while (0)

#define LOAD(v) __atomic_load_n(&(v), __ATOMIC_SEQ_CST)
#define STORE(v, x) __atomic_store_n(&(v), x, __ATOMIC_SEQ_CST)

// Operation 1 is UL_COMPARE_AND_WAIT. The wait returns 0 when it was woken, the wake when it woke a thread.
extern int __ulock_wait(uint32_t operation, void* addr, uint64_t value, uint32_t microseconds);
extern int __ulock_wake(uint32_t operation, void* addr, uint64_t value);

static int kind, stop, pause_between, handled;
static unsigned long counter;

static uint64_t now(void) {
  struct timespec ts;

  CHECK(clock_gettime(CLOCK_MONOTONIC, &ts) == 0 && ts.tv_nsec >= 0 && ts.tv_nsec < 1000000000);
  return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

static __attribute__((noinline)) void call(uint64_t* last) {
  static unsigned nobody;
  uint64_t t;

  switch (LOAD(kind)) {
    case 0:
      t = now();
      CHECK(t >= *last);
      *last = t;
      break;
    case 1:
      sched_yield();
      break;
    default:
      __ulock_wake(1, &nobody, 0);
  }
}

// Returns 0 if all values are as before the call. There are more of them than registers that a call keeps.
static __attribute__((noinline)) unsigned long kept(unsigned long x, uint64_t* last) {
  unsigned long a = x * 3, b = x ^ 0x55555555, c = x + 7, d = x * 5, e = ~x, f = x >> 1, g = x << 1, h = x - 9;

  __asm__ volatile("" : "+r"(a), "+r"(b));
  __asm__ volatile("" : "+r"(c), "+r"(d));
  __asm__ volatile("" : "+r"(e), "+r"(f));
  __asm__ volatile("" : "+r"(g), "+r"(h));
  call(last);
  return (a ^ x * 3) | (b ^ x ^ 0x55555555) | (c ^ (x + 7)) | (d ^ x * 5) | (e ^ ~x) | (f ^ x >> 1) | (g ^ x << 1) |
         (h ^ (x - 9));
}

static void* busy(void* a) {
  uint64_t last = 0;
  double sum = 0;

  while (!LOAD(stop)) {
    unsigned long c = LOAD(counter) + 1;

    CHECK(kept(c, &last) == 0);
    sum += 0.5;
    STORE(counter, c);
    // A signal waits until the thread is outside of the C library.
    for (volatile int i = LOAD(pause_between); i > 0; i--)
      ;
  }
  CHECK(sum > 0);
  return a;
}

static unsigned parking, word;

// A wake call only leaves the C library while some thread waits.
static void* waits(void* a) {
  while (!LOAD(parking))
    __ulock_wait(1, &parking, 0, 0);
  return a;
}

static void* waits_for_wake(void* a) {
  // The word does not change: only a wake ends the wait before the time limit.
  CHECK(__ulock_wait(1, &word, 0, 60000000) == 0);
  return a;
}

// Every wake finds the thread that waits for it.
static void wake_waiters(int n) {
  while (n--) {
    pthread_t t;

    CHECK(pthread_create(&t, NULL, waits_for_wake, NULL) == 0);
    while (__ulock_wake(1, &word, 0) != 0)
      sched_yield();
    CHECK(pthread_join(t, NULL) == 0);
  }
}

static pthread_t busy_thread, waiting_thread;

static void await_call(void) {
  unsigned long c = LOAD(counter);

  while (LOAD(counter) == c)
    usleep(100);
}

static void start(void) {
  STORE(stop, 0);
  STORE(parking, 0);
  CHECK(pthread_create(&waiting_thread, NULL, waits, NULL) == 0);
  while (__ulock_wake(1, &parking, 0) != 0)
    sched_yield();
  CHECK(pthread_create(&busy_thread, NULL, busy, NULL) == 0);
  await_call();
}

static void finish(void) {
  STORE(stop, 1);
  STORE(parking, 1);
  __ulock_wake(1, &parking, 0);
  CHECK(pthread_join(busy_thread, NULL) == 0 && pthread_join(waiting_thread, NULL) == 0);
}

static void on_signal(int s) {
  (void)s;
  __atomic_add_fetch(&handled, 1, __ATOMIC_SEQ_CST);
}

// The calls work in the child too, with new threads.
static void fork_now(void) {
  int st;
  pid_t pid = fork();

  CHECK(pid >= 0);
  if (!pid) {
    uint64_t last = 0;

    CHECK(kept(5, &last) == 0);
    start();
    finish();
    wake_waiters(3);
    _exit(0);
  }
  CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);
}

int main(void) {
  static const char* const names[] = {"clock", "yield", "wake"};
  int rounds = getenv("ROUNDS") ? atoi(getenv("ROUNDS")) : 50, verbose = getenv("VERBOSE") != NULL;

  signal(SIGUSR1, on_signal);
  wake_waiters(20);
  for (int k = 0; k < 3; k++) {
    uint64_t suspend = 0, sig = 0, t0, t, longest = 0;

    STORE(kind, k);
    STORE(pause_between, 0);
    start();
    mach_port_t p = pthread_mach_thread_np(busy_thread);
    for (int i = 0; i < rounds; i++) {
      await_call();
      t0 = now();
      CHECK(thread_suspend(p) == KERN_SUCCESS);
      t = now() - t0;
      suspend += t;
      longest = t > longest ? t : longest;
      CHECK(suspend < 5000000000u); // for all rounds: a call is not in the way of a suspension
      unsigned long c = LOAD(counter);
      usleep(200);
      CHECK(LOAD(counter) == c && thread_resume(p) == KERN_SUCCESS);
      if (i % 10 == 0)
        fork_now();
    }

    STORE(pause_between, 3000);
    for (int i = 0; i < rounds; i++) {
      int h = LOAD(handled);

      await_call();
      t0 = now();
      CHECK(pthread_kill(busy_thread, SIGUSR1) == 0);
      while (LOAD(handled) == h)
        usleep(50);
      t = now() - t0;
      sig += t;
      longest = t > longest ? t : longest;
    }
    finish();
    if (verbose)
      printf("%s: suspend %.0f us, signal %.0f us, longest %.0f us, %lu calls\n", names[k], suspend / 1e3 / rounds,
             sig / 1e3 / rounds, longest / 1e3, LOAD(counter));
  }
  puts("thread-frequent-calls: ok");
  return 0;
}
