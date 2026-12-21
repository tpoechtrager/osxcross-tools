// The return values of the pthread functions: mutex types and their errors, condition variables, read-write locks,
// keys, join and detach, attributes, names. The expected output, libc-pthread.expected, is from macOS 26 (x86_64).
// The default stack size of an attribute (512 KiB on macOS, 1 MiB here) is not compared.
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sched.h>
#include <semaphore.h>
#include <fcntl.h>
#define R(call) do { int r_ = (call); printf("%-62s -> %d\n", #call, r_); } while (0)
static int cnt; static void inc(void) { cnt++; }
static void* thr(void* a) { return a; }
int main(void)
{
  pthread_mutex_t m; pthread_mutexattr_t at; int t;
  pthread_mutexattr_init(&at);
  R(pthread_mutexattr_gettype(&at, &t)); printf("default type %d (NORMAL=%d)\n", t, PTHREAD_MUTEX_NORMAL);
  printf("PTHREAD_MUTEX_ERRORCHECK=%d RECURSIVE=%d DEFAULT=%d\n", PTHREAD_MUTEX_ERRORCHECK, PTHREAD_MUTEX_RECURSIVE, PTHREAD_MUTEX_DEFAULT);
  R(pthread_mutexattr_settype(&at, 99));
  R(pthread_mutexattr_settype(&at, PTHREAD_MUTEX_ERRORCHECK));
  pthread_mutex_init(&m, &at);
  R(pthread_mutex_lock(&m)); R(pthread_mutex_lock(&m)); R(pthread_mutex_trylock(&m)); R(pthread_mutex_unlock(&m)); R(pthread_mutex_unlock(&m));
  R(pthread_mutex_destroy(&m));
  R(pthread_mutexattr_settype(&at, PTHREAD_MUTEX_RECURSIVE));
  pthread_mutex_init(&m, &at);
  R(pthread_mutex_lock(&m)); R(pthread_mutex_lock(&m)); R(pthread_mutex_trylock(&m)); R(pthread_mutex_unlock(&m)); R(pthread_mutex_unlock(&m)); R(pthread_mutex_unlock(&m)); R(pthread_mutex_unlock(&m));
  R(pthread_mutex_destroy(&m));
  pthread_mutex_init(&m, 0);
  R(pthread_mutex_trylock(&m)); R(pthread_mutex_trylock(&m)); R(pthread_mutex_unlock(&m));
  R(pthread_mutex_destroy(&m));
  pthread_mutex_t sm = PTHREAD_MUTEX_INITIALIZER; R(pthread_mutex_lock(&sm)); R(pthread_mutex_unlock(&sm));
  pthread_mutex_init(&m, 0); pthread_mutex_lock(&m);
  struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); ts.tv_nsec += 20000000; if (ts.tv_nsec >= 1000000000) { ts.tv_sec++; ts.tv_nsec -= 1000000000; }
  /* cond */
  pthread_cond_t c = PTHREAD_COND_INITIALIZER;
  clock_gettime(CLOCK_REALTIME, &ts); ts.tv_nsec += 20000000; if (ts.tv_nsec >= 1000000000) { ts.tv_sec++; ts.tv_nsec -= 1000000000; }
  R(pthread_cond_timedwait(&c, &m, &ts)); printf("ETIMEDOUT=%d\n", ETIMEDOUT);
  struct timespec bad = {-1, 0}; R(pthread_cond_timedwait(&c, &m, &bad));
  struct timespec bad2 = {0, 2000000000}; R(pthread_cond_timedwait(&c, &m, &bad2));
  R(pthread_cond_signal(&c)); R(pthread_cond_broadcast(&c));
  pthread_mutex_unlock(&m);
  /* rwlock */
  pthread_rwlock_t rw = PTHREAD_RWLOCK_INITIALIZER;
  R(pthread_rwlock_rdlock(&rw)); R(pthread_rwlock_rdlock(&rw)); R(pthread_rwlock_trywrlock(&rw)); R(pthread_rwlock_unlock(&rw)); R(pthread_rwlock_unlock(&rw));
  R(pthread_rwlock_wrlock(&rw)); R(pthread_rwlock_tryrdlock(&rw)); R(pthread_rwlock_trywrlock(&rw)); R(pthread_rwlock_unlock(&rw)); R(pthread_rwlock_unlock(&rw));
  /* keys */
  pthread_key_t k; R(pthread_key_create(&k, 0)); R(pthread_setspecific(k, (void*)5)); printf("getspecific %ld\n", (long)pthread_getspecific(k));
  R(pthread_key_delete(k)); R(pthread_setspecific(k, (void*)1)); printf("getspecific after delete %ld\n", (long)pthread_getspecific(k));
  R(pthread_key_delete(9999));
  R(pthread_setspecific(9999, 0));
  /* create / join / detach */
  pthread_t th; void* rv; R(pthread_create(&th, 0, thr, (void*)7)); R(pthread_join(th, &rv)); printf("joined %ld\n", (long)rv);
  R(pthread_join(th, &rv));
  R(pthread_join(pthread_self(), &rv));
  R(pthread_create(&th, 0, thr, 0)); R(pthread_detach(th));
  usleep(20000);
  pthread_attr_t pa; pthread_attr_init(&pa); size_t ss; R(pthread_attr_getstacksize(&pa, &ss));
  R(pthread_attr_setstacksize(&pa, 100)); R(pthread_attr_setstacksize(&pa, 1 << 20)); R(pthread_attr_getstacksize(&pa, &ss)); printf("stack now %zu\n", ss);
  int ds; R(pthread_attr_getdetachstate(&pa, &ds)); printf("detachstate %d JOINABLE=%d DETACHED=%d\n", ds, PTHREAD_CREATE_JOINABLE, PTHREAD_CREATE_DETACHED);
  R(pthread_attr_setdetachstate(&pa, 7));
  int pol; struct sched_param sp; R(pthread_getschedparam(pthread_self(), &pol, &sp)); printf("policy %d (OTHER=%d FIFO=%d RR=%d)\n", pol, SCHED_OTHER, SCHED_FIFO, SCHED_RR);
  printf("equal %d self!=0 %d\n", pthread_equal(pthread_self(), pthread_self()), pthread_self() != 0);
  char name[64] = ""; R(pthread_getname_np(pthread_self(), name, sizeof name)); printf("main name '%s'\n", name);
  R(pthread_setname_np("worker")); R(pthread_getname_np(pthread_self(), name, sizeof name)); printf("name '%s'\n", name);
  printf("main thread %d\n", pthread_main_np());
  size_t sz = pthread_get_stacksize_np(pthread_self()); printf("main stacksize>0 %d\n", sz > 0);
  /* once */
  static pthread_once_t once = PTHREAD_ONCE_INIT; R(pthread_once(&once, inc)); R(pthread_once(&once, inc)); printf("once count %d\n", cnt);
  /* sched */
  printf("sched_yield %d\n", sched_yield());
  /* spin / barrier availability */
  return 0;
}
