/* Mutexes, condition variables, atomics, joins and per-thread state. */
//--- thr-mutex.c
/* Four threads increment a counter with a mutex (a read-modify-write that a switch could break), plus a
   trylock check. Exit 0 when the total is right. */
#include <pthread.h>
#include <stdio.h>
#define N 4
#define ROUNDS 20000
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static volatile long counter;
static void *work(void *arg)
{
  (void) arg;
  for (int i = 0; i < ROUNDS; i++)
    {
      pthread_mutex_lock(&m);
      long v = counter;
      if ((i & 255) == 0) sched_yield();   /* a switch inside the critical section */
      counter = v + 1;
      pthread_mutex_unlock(&m);
    }
  return 0;
}
int main(void)
{
  pthread_t t[N];
  for (int i = 0; i < N; i++)
    if (pthread_create(&t[i], 0, work, 0)) { puts("create failed"); return 1; }
  for (int i = 0; i < N; i++)
    pthread_join(t[i], 0);
  printf("counter %ld\n", counter);
  if (pthread_mutex_trylock(&m) != 0) return 2;
  if (pthread_mutex_trylock(&m) == 0) return 3;
  pthread_mutex_unlock(&m);
  return counter == (long) N * ROUNDS ? 0 : 4;
}
//--- thr-cond.c
/* Producer and consumers with a condition variable and a queue of 4 entries. */
#include <pthread.h>
#include <stdio.h>
#define ITEMS 500
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t not_empty = PTHREAD_COND_INITIALIZER, not_full = PTHREAD_COND_INITIALIZER;
static int q[4], head, n, done;
static long sum[2];
static void *producer(void *arg)
{
  (void) arg;
  for (int i = 1; i <= ITEMS; i++)
    {
      pthread_mutex_lock(&m);
      while (n == 4)
        pthread_cond_wait(&not_full, &m);
      q[(head + n++) % 4] = i;
      pthread_cond_signal(&not_empty);
      pthread_mutex_unlock(&m);
    }
  pthread_mutex_lock(&m);
  done = 1;
  pthread_cond_broadcast(&not_empty);
  pthread_mutex_unlock(&m);
  return 0;
}
static void *consumer(void *arg)
{
  long *s = arg;
  for (;;)
    {
      pthread_mutex_lock(&m);
      while (n == 0 && !done)
        pthread_cond_wait(&not_empty, &m);
      if (n == 0)
        {
          pthread_mutex_unlock(&m);
          return 0;
        }
      *s += q[head];
      head = (head + 1) % 4;
      n--;
      pthread_cond_signal(&not_full);
      pthread_mutex_unlock(&m);
    }
}
int main(void)
{
  pthread_t p, c1, c2;
  pthread_create(&c1, 0, consumer, &sum[0]);
  pthread_create(&c2, 0, consumer, &sum[1]);
  pthread_create(&p, 0, producer, 0);
  pthread_join(p, 0);
  pthread_join(c1, 0);
  pthread_join(c2, 0);
  printf("sum %ld\n", sum[0] + sum[1]);
  return sum[0] + sum[1] == (long) ITEMS * (ITEMS + 1) / 2 ? 0 : 1;
}
//--- thr-barrier.c
/* A spin barrier with atomics: a thread waits for the others by polling, so only the preemption by
   instruction count lets the others run. 4 threads, 30 rounds; after each round all must see the same sum. */
#include <pthread.h>
#include <stdio.h>
#define N 4
#define ROUNDS 30
static int arrived, generation;
static int total, bad;
static void barrier(void)
{
  int gen = __atomic_load_n(&generation, __ATOMIC_ACQUIRE);
  if (__atomic_add_fetch(&arrived, 1, __ATOMIC_ACQ_REL) == N)
    {
      __atomic_store_n(&arrived, 0, __ATOMIC_RELAXED);
      __atomic_add_fetch(&generation, 1, __ATOMIC_RELEASE);
    }
  else
    while (__atomic_load_n(&generation, __ATOMIC_ACQUIRE) == gen)
      ;
}
static void *work(void *arg)
{
  (void) arg;
  for (int r = 1; r <= ROUNDS; r++)
    {
      __atomic_add_fetch(&total, 1, __ATOMIC_RELAXED);
      barrier();
      if (__atomic_load_n(&total, __ATOMIC_RELAXED) != r * N)
        __atomic_add_fetch(&bad, 1, __ATOMIC_RELAXED);
      barrier();
    }
  return 0;
}
int main(void)
{
  pthread_t t[N];
  for (int i = 0; i < N; i++)
    pthread_create(&t[i], 0, work, 0);
  for (int i = 0; i < N; i++)
    pthread_join(t[i], 0);
  printf("total %d bad %d\n", total, bad);
  return total == N * ROUNDS && !bad ? 0 : 1;
}
//--- thr-cas.c
/* A compare-and-swap loop from 4 threads; the total is checked. A store-exclusive that succeeds after a
   thread switch (a stale exclusive monitor) loses increments. */
#include <pthread.h>
#include <stdio.h>
#define N 4
#define ROUNDS 20000
static long counter;
static void *work(void *arg)
{
  (void) arg;
  for (int i = 0; i < ROUNDS; i++)
    {
      long old = __atomic_load_n(&counter, __ATOMIC_RELAXED);
      while (!__atomic_compare_exchange_n(&counter, &old, old + 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
        ;
    }
  return 0;
}
int main(void)
{
  pthread_t t[N];
  for (int i = 0; i < N; i++)
    pthread_create(&t[i], 0, work, 0);
  for (int i = 0; i < N; i++)
    pthread_join(t[i], 0);
  printf("counter %ld\n", counter);
  return counter == (long) N * ROUNDS ? 0 : 1;
}
//--- thr-excl.c
/* The exclusive monitor must be cleared by a thread switch: thread A loads exclusively, yields, thread B
   writes the same value to the same word, A's store-exclusive must fail (it must report 1). */
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
static volatile unsigned word = 5;
static volatile int stage, result = -1;
static void *a(void *arg)
{
  (void) arg;
  unsigned v, st;
#if defined(__aarch64__)
  __asm__ volatile("ldxr %w0, [%2]" : "=&r"(v), "+m"(word) : "r"(&word));
  stage = 1;
  while (stage != 2)
    sched_yield();
  __asm__ volatile("stxr %w0, %w1, [%2]" : "=&r"(st) : "r"(v), "r"(&word) : "memory");
#else
  __asm__ volatile("ldrex %0, [%2]" : "=&r"(v), "+m"(word) : "r"(&word));
  stage = 1;
  while (stage != 2)
    sched_yield();
  __asm__ volatile("strex %0, %1, [%2]" : "=&r"(st) : "r"(v), "r"(&word) : "memory");
#endif
  result = st;
  return 0;
}
static void *b(void *arg)
{
  (void) arg;
  while (stage != 1)
    sched_yield();
  word = 5;
  stage = 2;
  return 0;
}
int main(void)
{
  pthread_t x, y;
  pthread_create(&x, 0, a, 0);
  pthread_create(&y, 0, b, 0);
  pthread_join(x, 0);
  pthread_join(y, 0);
  printf("store-exclusive status %d\n", result);
  return result == 1 ? 0 : 1;
}
//--- thr-atomic.c
/* Atomic operations from 8 threads that start together: the sums must be exact. A fetch-add, a compare-exchange
   loop, a spin lock around a plain counter, a bit toggled by each thread, and a 64-bit counter (ldrexd on 32-bit
   ARM). ROUNDS (environment) sets the rounds of each thread. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#define NT 8
static long rounds = 100000;
static volatile int go;
static long fetch_add, cas_count, guarded;
static volatile int lock;
static unsigned bits;
static unsigned long long wide __attribute__((aligned(8)));
static void* work(void* arg)
{
  long id = (long) arg;
  while (!__atomic_load_n(&go, __ATOMIC_ACQUIRE))
    ;
  for (long i = 0; i < rounds; i++)
    {
      __atomic_fetch_add(&fetch_add, 1, __ATOMIC_RELAXED);
      long old = __atomic_load_n(&cas_count, __ATOMIC_RELAXED);
      while (!__atomic_compare_exchange_n(&cas_count, &old, old + 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
        ;
      while (__atomic_exchange_n(&lock, 1, __ATOMIC_ACQUIRE))
        ;
      guarded++;
      __atomic_store_n(&lock, 0, __ATOMIC_RELEASE);
      __atomic_fetch_xor(&bits, 1u << id, __ATOMIC_ACQ_REL);
      __atomic_fetch_add(&wide, 0x100000001ull, __ATOMIC_SEQ_CST);
    }
  return 0;
}
int main(void)
{
  pthread_t t[NT];
  if (getenv("ROUNDS"))
    rounds = atol(getenv("ROUNDS"));
  for (long i = 0; i < NT; i++)
    if (pthread_create(&t[i], 0, work, (void*) i))
      return 2;
  __atomic_store_n(&go, 1, __ATOMIC_RELEASE);
  for (int i = 0; i < NT; i++)
    pthread_join(t[i], 0);
  long want = rounds * NT;
  unsigned long long wwant = (unsigned long long) want * 0x100000001ull;
  /* a bit is toggled ROUNDS times: set when ROUNDS is odd */
  unsigned bwant = rounds & 1 ? (1u << NT) - 1 : 0;
  printf("fetch_add %ld cas %ld guarded %ld bits %x wide %llx\n", fetch_add, cas_count, guarded, bits, wide);
  return fetch_add == want && cas_count == want && guarded == want && bits == bwant && wide == wwant ? 0 : 1;
}
//--- thr-deadlock.c
/* Two threads wait for each other (ABBA): the loader stops with status 122. */
#include <pthread.h>
#include <stdio.h>
static pthread_mutex_t a = PTHREAD_MUTEX_INITIALIZER, b = PTHREAD_MUTEX_INITIALIZER;
static int step1, step2;
static void *t1(void *x)
{
  (void) x;
  pthread_mutex_lock(&a);
  step1 = 1;
  while (!step2) sched_yield();
  pthread_mutex_lock(&b);
  return 0;
}
int main(void)
{
  pthread_t t;
  pthread_create(&t, 0, t1, 0);
  pthread_mutex_lock(&b);
  step2 = 1;
  while (!step1) sched_yield();
  pthread_mutex_lock(&a);
  puts("not reached");
  return 0;
}
//--- thr-join.c
/* pthread_join return values, pthread_exit, detach, thread ids, key destructors. */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
static int destroyed;
static pthread_key_t key;
static void dtor(void *p) { destroyed += (int) (long) p; }
static void *ret_arg(void *arg) { return (void *) ((long) arg * 2); }
static void *early(void *arg) { pthread_setspecific(key, (void *) 7); pthread_exit(arg); return 0; }
static void *detached(void *arg) { (void) arg; return 0; }
static void *check_self(void *arg)
{
  *(pthread_t *) arg = pthread_self();
  return (void *) (long) (pthread_getspecific(key) == 0 ? 11 : 99);   /* values are per thread */
}
int main(void)
{
  pthread_t t[6];
  void *r;
  pthread_key_create(&key, dtor);
  pthread_setspecific(key, (void *) 3);
  for (long i = 0; i < 6; i++)
    pthread_create(&t[i], 0, ret_arg, (void *) (i + 1));
  for (long i = 5; i >= 0; i--)        /* join in the other order */
    {
      if (pthread_join(t[i], &r) || r != (void *) ((i + 1) * 2)) { printf("join %ld: %p\n", i, r); return 1; }
    }
  if (pthread_join(t[0], &r) != ESRCH) return 2;
  pthread_create(&t[0], 0, early, (void *) 42);
  if (pthread_join(t[0], &r) || r != (void *) 42) return 3;
  if (destroyed != 7) { printf("destroyed %d\n", destroyed); return 4; }
  pthread_t self2 = 0;
  pthread_create(&t[1], 0, check_self, &self2);
  pthread_join(t[1], &r);
  if (r != (void *) 11 || !pthread_equal(self2, t[1]) || pthread_equal(self2, pthread_self())) return 5;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
  pthread_attr_setstacksize(&at, 65536);
  if (pthread_create(&t[2], &at, detached, 0)) return 6;
  sched_yield();
  if (pthread_join(t[2], &r) == 0) return 7;   /* detached: EINVAL or ESRCH */
  if (pthread_join(pthread_self(), &r) != EDEADLK) return 8;
  /* more threads than slots at a time are fine when they end: 200 in sequence */
  for (int i = 0; i < 200; i++)
    {
      if (pthread_create(&t[3], 0, ret_arg, (void *) 1)) { printf("create %d failed\n", i); return 9; }
      pthread_join(t[3], &r);
    }
  puts("ok");
  return 0;
}
//--- thr-tls.c
/* Thread-local variables and keys with several threads: each has its own value. */
#include <pthread.h>
#include <stdio.h>
#define N 4
#if defined(__aarch64__)
static __thread int tl = 100;
static __thread char buf[64];
#define HAVE_TLS 1
#endif
static pthread_key_t key;
static int errors;
static void *work(void *arg)
{
  long id = (long) arg;
  pthread_setspecific(key, arg);
  for (int i = 0; i < 1000; i++)
    {
#ifdef HAVE_TLS
      tl += 1;
      buf[i & 63] = (char) id;
#endif
      if (i % 100 == 0) sched_yield();
      if (pthread_getspecific(key) != arg) __atomic_add_fetch(&errors, 1, __ATOMIC_RELAXED);
    }
#ifdef HAVE_TLS
  if (tl != 1100 || buf[0] != (char) id || buf[63] != (char) id) __atomic_add_fetch(&errors, 1, __ATOMIC_RELAXED);
#endif
  return 0;
}
int main(void)
{
  pthread_t t[N];
  pthread_key_create(&key, 0);
  for (long i = 0; i < N; i++)
    pthread_create(&t[i], 0, work, (void *) (i + 1));
  for (int i = 0; i < N; i++)
    pthread_join(t[i], 0);
#ifdef HAVE_TLS
  if (tl != 100) errors++;   /* the main thread's own */
#endif
  printf("errors %d\n", errors);
  return errors;
}
//--- thr-fp.c
/* Floating point and vector registers are per thread: each thread sums a series and yields in between. */
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#define N 3
static double res[N];
static void *work(void *arg)
{
  long id = (long) arg;
  double s = 0, x = id;
  float f = (float) id;
  for (int i = 1; i <= 3000; i++)
    {
      s += x / i;
      f = f * 1.0001f + 1.0f;
      if (i % 300 == 0) sched_yield();
    }
  res[id] = s + f;
  return 0;
}
int main(void)
{
  pthread_t t[N];
  double ref[N];
  for (long id = 0; id < N; id++)
    {
      double s = 0, x = id;
      float f = (float) id;
      for (int i = 1; i <= 3000; i++) { s += x / i; f = f * 1.0001f + 1.0f; }
      ref[id] = s + f;
    }
  for (long i = 0; i < N; i++)
    pthread_create(&t[i], 0, work, (void *) i);
  for (int i = 0; i < N; i++)
    pthread_join(t[i], 0);
  for (int i = 0; i < N; i++)
    if (res[i] != ref[i]) { printf("thread %d: %f != %f\n", i, res[i], ref[i]); return 1; }
  puts("ok");
  return 0;
}
