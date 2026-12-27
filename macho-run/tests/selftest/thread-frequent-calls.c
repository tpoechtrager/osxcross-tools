// Threads that do nothing but make one short call after another (read the clock, yield, wake), so that they are mostly
// inside of it: thread_suspend and fork still reach them, a signal does as soon as they do something else, and no call
// changes a register that it has to keep.
// The numbers are printed with VERBOSE=1. ROUNDS sets the most rounds per call, 8 or more.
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

enum { MAX_CALLS = 20000, MIN_ROUNDS = 8 };

#define LOAD(v) __atomic_load_n(&(v), __ATOMIC_SEQ_CST)
#define STORE(v, x) __atomic_store_n(&(v), x, __ATOMIC_SEQ_CST)

// Operation 1 is UL_COMPARE_AND_WAIT, 3 the same for a word that other processes share. The wait returns 0 when it was woken, the wake when it woke a thread.
extern int __ulock_wait(uint32_t operation, void* addr, uint64_t value, uint32_t microseconds);
extern int __ulock_wake(uint32_t operation, void* addr, uint64_t value);

static int kind, stop, pause_between, handled;
static unsigned long counter;
static unsigned words[8192], *nobody = words, nobody_operation = 3; // nobody waits for this word
static pthread_t busy_thread, waiting_thread, busy_self;

static uint64_t now(void) {
  struct timespec ts;

  CHECK(clock_gettime(CLOCK_MONOTONIC, &ts) == 0 && ts.tv_nsec >= 0 && ts.tv_nsec < 1000000000);
  return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

static __attribute__((noinline)) void call(uint64_t* last) {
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
      __ulock_wake(nobody_operation, nobody, 0);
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

  STORE(busy_self, pthread_self());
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

#ifdef __x86_64__
// Set where the wake is a function of the native helper (see direct-calls).
extern long (*mrun_direct_wake)(volatile void* addr, long n);
static long (*real_wake)(volatile void*, long);
static unsigned long direct_wakes;

static long count_wake(volatile void* addr, long n) {
  if (pthread_equal(pthread_self(), LOAD(busy_self)))
    __atomic_add_fetch(&direct_wakes, 1, __ATOMIC_SEQ_CST);
  return real_wake(addr, n);
}
#endif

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

static void await_call(void) {
  unsigned long c = LOAD(counter);

  while (LOAD(counter) == c)
    usleep(100);
}

// The thread that wakes nobody is really in the function of the helper, not only at the count of the waiters.
static void await_direct_wake(void) {
#ifdef __x86_64__
  if (LOAD(kind) == 2 && real_wake) {
    unsigned long c = LOAD(direct_wakes);

    while (LOAD(direct_wakes) == c)
      usleep(100);
  }
#endif
}

// A wake only leaves the C library if the word is shared, or if a thread waits for a word with the same hash. The function
// of the helper is only used for the latter: finds such a word while a thread waits for another one.
static void choose_word(void) {
#ifdef __x86_64__
  if (real_wake) {
    unsigned long c = LOAD(direct_wakes);
    unsigned i = 0;

    STORE(busy_self, pthread_self());
    while (__ulock_wake(1, &words[i], 0), LOAD(direct_wakes) == c)
      CHECK(++i < sizeof words / sizeof *words);
    nobody = &words[i];
    nobody_operation = 1;
  }
#endif
}

static void start(void) {
  STORE(stop, 0);
  STORE(parking, 0);
  CHECK(pthread_create(&waiting_thread, NULL, waits, NULL) == 0);
  while (__ulock_wake(1, &parking, 0) != 0)
    sched_yield();
  choose_word();
  CHECK(pthread_create(&busy_thread, NULL, busy, NULL) == 0);
  await_call();
  await_direct_wake();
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

// Whether there is another round after N ones since T0. A busy host needs longer for a round, so there are fewer then.
static int more(int n, int rounds, uint64_t t0) {
  return n < rounds && (n < MIN_ROUNDS || now() - t0 < 8000000000u);
}

static int order(const void* a, const void* b) {
  unsigned long x = *(const unsigned long*)a, y = *(const unsigned long*)b;

  return (x > y) - (x < y);
}

int main(void) {
  static const char* const names[] = {"clock", "yield", "wake"};
  unsigned long* calls; // that the other thread makes until it is suspended
  int rounds = getenv("ROUNDS") ? atoi(getenv("ROUNDS")) : 50, verbose = getenv("VERBOSE") != NULL;

  signal(SIGUSR1, on_signal);
  CHECK(rounds >= MIN_ROUNDS && (calls = calloc((size_t)rounds, sizeof *calls)) != NULL);
#ifdef __x86_64__
  if ((real_wake = mrun_direct_wake))
    mrun_direct_wake = count_wake;
#endif
  wake_waiters(20);
  for (int k = 0; k < 3; k++) {
    uint64_t suspend = 0, sig = 0, t0, t, longest = 0, begin;
    int n;

    STORE(kind, k);
    STORE(pause_between, 0);
    start();
    mach_port_t p = pthread_mach_thread_np(busy_thread);
    begin = now();
    for (n = 0; more(n, rounds, begin); n++) {
      await_call();
      await_direct_wake();
      unsigned long before = LOAD(counter);
      t0 = now();
      CHECK(thread_suspend(p) == KERN_SUCCESS);
      t = now() - t0;
      suspend += t;
      longest = t > longest ? t : longest;
      unsigned long c = LOAD(counter);
      calls[n] = c - before;
      usleep(200);
      CHECK(LOAD(counter) == c && thread_resume(p) == KERN_SUCCESS);
      if (n % 10 == 0)
        fork_now();
    }

    // A call is not in the way of a suspension. A busy host can delay a request, but not most of them by so many calls.
    suspend /= (unsigned)n;
    qsort(calls, (size_t)n, sizeof *calls, order);
    if (verbose)
      printf("%s: %lu calls until a suspension (lower quartile), %lu at most\n", names[k], calls[n / 4],
             calls[n - 1]);
    CHECK(calls[n / 4] < MAX_CALLS);

    STORE(pause_between, 3000);
    begin = now();
    for (n = 0; more(n, rounds, begin); n++) {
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
      printf("%s: suspend %.0f us, signal %.0f us, longest %.0f us, %lu calls\n", names[k], suspend / 1e3,
             sig / 1e3 / n, longest / 1e3, LOAD(counter));
  }
  puts("thread-frequent-calls: ok");
  return 0;
}
