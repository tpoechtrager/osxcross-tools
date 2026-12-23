/* Atomic instructions of LSE in several threads, which macho-run --native emulates on a CPU without them: they are
   atomic towards each other and towards ldxr and stxr, and a thread that is inside one can be suspended, interrupted by
   a signal and copied by fork. ROUNDS=N sets the length. */
#include <mach/mach.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#define LSE __attribute__((noinline, target("lse")))

static int failed, rounds = 20000;

#define CHECK(cond)                                                      \
  do {                                                                   \
    if (!(cond)) {                                                       \
      printf("a64-m1-threads: line %d: %s\n", __LINE__, #cond);          \
      __atomic_store_n(&failed, 1, __ATOMIC_SEQ_CST);                    \
    }                                                                    \
  } while (0)

LSE static uint64_t ldadd(uint64_t *p, uint64_t v)
{
  uint64_t old;

  __asm__ volatile("ldaddal %1, %0, [%2]" : "=r"(old) : "r"(v), "r"(p) : "memory");
  return old;
}

LSE static uint64_t cas(uint64_t *p, uint64_t expected, uint64_t v)
{
  __asm__ volatile("casal %0, %1, [%2]" : "+r"(expected) : "r"(v), "r"(p) : "memory");
  return expected;
}

LSE static uint32_t swpb(uint8_t *p, uint32_t v)
{
  uint32_t old;

  __asm__ volatile("swpalb %w1, %w0, [%2]" : "=r"(old) : "r"(v), "r"(p) : "memory");
  return old;
}

static void add_exclusive(uint64_t *p, uint64_t v)
{
  uint64_t old;
  uint32_t busy;

  __asm__ volatile("1:\n\tldaxr %0, [%2]\n\tadd %0, %0, %3\n\tstlxr %w1, %0, [%2]\n\tcbnz %w1, 1b"
                   : "=&r"(old), "=&r"(busy) : "r"(p), "r"(v) : "memory");
}

/* Four ways to count. */

static uint64_t counter, locked_counter;
static uint8_t lock;

static void *count(void *arg)
{
  for (int i = 0; i < rounds; i++) {
    uint64_t seen;

    switch ((int) (long) arg % 4) {
      case 0:
        ldadd(&counter, 1);
        break;
      case 1:
        add_exclusive(&counter, 1);
        break;
      case 2:
        for (uint64_t v = __atomic_load_n(&counter, __ATOMIC_RELAXED); (seen = cas(&counter, v, v + 1)) != v; v = seen)
          ;
        break;
      case 3:
        while (swpb(&lock, 1))
          sched_yield();
        locked_counter++;
        __atomic_store_n(&lock, 0, __ATOMIC_RELEASE);
        ldadd(&counter, 1);
        break;
    }
  }

  return 0;
}

static void test_count(void)
{
  pthread_t t[8];

  for (long i = 0; i < 8; i++)
    pthread_create(&t[i], 0, count, (void *) i);
  for (int i = 0; i < 8; i++)
    pthread_join(t[i], 0);
  CHECK(counter == 8ull * (uint64_t) rounds);
  CHECK(locked_counter == 2ull * (uint64_t) rounds);
}

/* Pairs. The comparisons of the readers fail, and what they see must be a pair that was stored. This does not show that
   the emulation of casp stores the old pair back, which makes the load of a pair atomic: the Cortex cores that were tried
   load it at once anyway. a64-m1-faults notices a missing store on a read-only page. */

static _Alignas(16) uint64_t pair[2], half[1];
static int stop;

static void *write_pairs(void *arg)
{
  for (uint64_t v = 0; !__atomic_load_n(&stop, __ATOMIC_RELAXED); v = ~v) {
    uint64_t a, b;
    uint32_t busy;

    __asm__ volatile("1:\n\tldxp %0, %1, [%3]\n\tstlxp %w2, %4, %4, [%3]\n\tcbnz %w2, 1b"
                     : "=&r"(a), "=&r"(b), "=&r"(busy) : "r"(pair), "r"(v) : "memory");
    __atomic_store_n(half, v, __ATOMIC_RELEASE);
    /* Without a pause, a slow core hardly ever wins the word against a fast one. */
    for (volatile int i = 0; i < 100; i++)
      ;
  }

  return arg;
}

LSE static void *read_pairs(void *arg)
{
  uint64_t zeros = 0, ones = 0;

  /* Until it has seen both, but not for ever: with --green-threads the threads take turns. */
  for (int i = 0; i < rounds || (!(zeros && ones) && i < 100 * rounds); i++) {
    register uint64_t x0 __asm__("x0") = 1;
    register uint64_t x1 __asm__("x1") = 2;
    register uint64_t x2 __asm__("x2") = 3;
    register uint64_t x3 __asm__("x3") = 4;

    __asm__ volatile("caspal x0, x1, x2, x3, [%2]" : "+r"(x0), "+r"(x1) : "r"(pair), "r"(x2), "r"(x3) : "memory");
    CHECK(x0 == x1 && (x0 == 0 || x0 == ~0ull));
    zeros += x0 == 0;
    ones += x0 != 0;

    x0 = 1, x1 = 2, x2 = 3, x3 = 4;
    __asm__ volatile("caspal w0, w1, w2, w3, [%2]" : "+r"(x0), "+r"(x1) : "r"(half), "r"(x2), "r"(x3) : "memory");
    CHECK(x0 == x1 && (x0 == 0 || x0 == 0xffffffff));
  }

  CHECK(zeros && ones);
  return arg;
}

static void test_pairs(void)
{
  pthread_t w, r[3];

  pthread_create(&w, 0, write_pairs, 0);
  for (int i = 0; i < 3; i++)
    pthread_create(&r[i], 0, read_pairs, 0);
  for (int i = 0; i < 3; i++)
    pthread_join(r[i], 0);
  __atomic_store_n(&stop, 1, __ATOMIC_SEQ_CST);
  pthread_join(w, 0);
}

/* thread_suspend and signals while all threads change the same word. */

static uint64_t contended, handled, turns[4];

static void on_usr1(int sig)
{
  (void) sig;
  ldadd(&handled, 1);
  ldadd(&contended, 1);
}

static void *contend(void *arg)
{
  uint64_t *mine = &turns[(long) arg];

  while (!__atomic_load_n(&stop, __ATOMIC_RELAXED)) {
    ldadd(&contended, 1);
    __atomic_store_n(mine, *mine + 1, __ATOMIC_RELEASE);
  }

  return 0;
}

static void test_suspend(void)
{
  pthread_t t[4];

  stop = 0;
  signal(SIGUSR1, on_usr1);
  for (long i = 0; i < 4; i++)
    pthread_create(&t[i], 0, contend, (void *) i);

  for (int i = 0; i < 400; i++) {
    const int n = i % 4;
    const mach_port_t p = pthread_mach_thread_np(t[n]);

    CHECK(thread_suspend(p) == KERN_SUCCESS);
    uint64_t seen = __atomic_load_n(&turns[n], __ATOMIC_ACQUIRE);

    ldadd(&contended, 1);
    CHECK(__atomic_load_n(&turns[n], __ATOMIC_ACQUIRE) == seen);
    CHECK(thread_resume(p) == KERN_SUCCESS);

    seen = ldadd(&handled, 0);
    pthread_kill(t[n], SIGUSR1);
    while (ldadd(&handled, 0) == seen)
      sched_yield();
  }

  __atomic_store_n(&stop, 1, __ATOMIC_SEQ_CST);
  for (int i = 0; i < 4; i++)
    pthread_join(t[i], 0);
  CHECK(handled == 400);
  CHECK(contended == turns[0] + turns[1] + turns[2] + turns[3] + 800);
}

/* A child of fork has its own copy, one of vfork the memory of the parent. */

static void test_fork(void)
{
  pthread_t t[2];

  stop = 0;
  for (long i = 0; i < 2; i++)
    pthread_create(&t[i], 0, contend, (void *) i);

  for (int i = 0; i < 20; i++) {
    static uint64_t word;
    int status = -1;
    pid_t pid = i % 2 ? vfork() : fork();

    if (pid == 0) {
      const uint64_t old = ldadd(&word, 1);

      _exit(old == (uint64_t) i / 2 && cas(&word, old + 1, old + 1) == old + 1 ? 0 : 1);
    }
    CHECK(pid > 0 && waitpid(pid, &status, 0) == pid && status == 0);
    /* vfork copies the memory as fork does where macho-run cannot share it. */
    word = (uint64_t) (i + 1) / 2;
  }

  __atomic_store_n(&stop, 1, __ATOMIC_SEQ_CST);
  for (int i = 0; i < 2; i++)
    pthread_join(t[i], 0);
}

int main(void)
{
  if (getenv("ROUNDS"))
    rounds = atoi(getenv("ROUNDS"));
  test_count();
  test_pairs();
  test_suspend();
  test_fork();
  return failed;
}
