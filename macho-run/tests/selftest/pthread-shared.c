/* Mutexes, condition variables and rwlocks with PTHREAD_PROCESS_SHARED in memory that a parent and its child share. Both
   processes take turns, so each one has to wake the other. The exit code is the number of the first check that fails.
   TURNS is set for Unicorn, where atomic instructions are not atomic for other processes, and for the green threads. */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

static int n;
#define CHECK(c)                                                                                                       \
  do {                                                                                                                 \
    n++;                                                                                                               \
    if (!(c)) {                                                                                                        \
      fprintf(stderr, "check %d: %s (line %d)\n", n, #c, __LINE__);                                                    \
      return n;                                                                                                        \
    }                                                                                                                  \
  } while (0)

int __ulock_wait(unsigned op, void* addr, unsigned long long value, unsigned us);
int __ulock_wake(unsigned op, void* addr, unsigned long long value);
enum { WaitShared = 3 }; /* UL_COMPARE_AND_WAIT_SHARED */

enum { Turns = 500 };
static int adds = 20000;

struct shared {
  pthread_mutex_t normal, recursive, checking;
  pthread_cond_t cond;
  pthread_rwlock_t rw;
  int turn;
  unsigned word;
  long adds, writes;
};

/* Two threads of each process count under the recursive mutex and the rwlock. */
static void* count(void* arg) {
  struct shared* s = arg;

  for (int i = 0; i < adds; i++) {
    pthread_mutex_lock(&s->recursive);
    pthread_mutex_lock(&s->recursive);
    s->adds++;
    pthread_mutex_unlock(&s->recursive);
    pthread_mutex_unlock(&s->recursive);

    if (i % 4) {
      pthread_rwlock_rdlock(&s->rw);
    } else {
      pthread_rwlock_wrlock(&s->rw);
      s->writes++;
    }
    pthread_rwlock_unlock(&s->rw);
  }

  return NULL;
}

static int turns(struct shared* s, int me) {
  pthread_t t;

  for (int i = 0; i < Turns; i++) {
    CHECK(pthread_mutex_lock(&s->normal) == 0);
    while (s->turn % 2 != me)
      CHECK(pthread_cond_wait(&s->cond, &s->normal) == 0);
    s->turn++;
    CHECK(pthread_mutex_unlock(&s->normal) == 0);
    CHECK(pthread_cond_signal(&s->cond) == 0);
  }

  for (unsigned i = 0; i < Turns; i++) {
    unsigned w;

    while ((w = __atomic_load_n(&s->word, __ATOMIC_SEQ_CST)) % 2 != (unsigned)me)
      __ulock_wait(WaitShared, &s->word, w, 0);
    __atomic_add_fetch(&s->word, 1, __ATOMIC_SEQ_CST);
    __ulock_wake(WaitShared, &s->word, 0);
  }

  CHECK(pthread_create(&t, NULL, count, s) == 0);
  count(s);
  CHECK(pthread_join(t, NULL) == 0);
  return 0;
}

int main(void) {
  struct shared* s = mmap(NULL, sizeof *s, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
  pthread_mutexattr_t ma;
  pthread_condattr_t ca;
  pthread_rwlockattr_t ra;
  struct {
    pthread_condattr_t attr;
    int after;
  } fits = {.after = 1};
  int status, fds[2];
  char c;

  CHECK(pthread_condattr_init(&fits.attr) == 0 && fits.after == 1);

  if (getenv("TURNS"))
    adds = 0;
  CHECK(s != MAP_FAILED);
  CHECK(pthread_mutexattr_init(&ma) == 0 && pthread_mutexattr_setpshared(&ma, PTHREAD_PROCESS_SHARED) == 0);
  CHECK(pthread_condattr_init(&ca) == 0 && pthread_condattr_setpshared(&ca, PTHREAD_PROCESS_SHARED) == 0);
  CHECK(pthread_rwlockattr_init(&ra) == 0 && pthread_rwlockattr_setpshared(&ra, PTHREAD_PROCESS_SHARED) == 0);
  CHECK(pthread_mutex_init(&s->normal, &ma) == 0);
  CHECK(pthread_mutexattr_settype(&ma, PTHREAD_MUTEX_RECURSIVE) == 0 && pthread_mutex_init(&s->recursive, &ma) == 0);
  CHECK(pthread_mutexattr_settype(&ma, PTHREAD_MUTEX_ERRORCHECK) == 0 && pthread_mutex_init(&s->checking, &ma) == 0);
  CHECK(pthread_cond_init(&s->cond, &ca) == 0 && pthread_rwlock_init(&s->rw, &ra) == 0);

  /* The main threads of both processes have the same number, but only one of them is the owner. */
  CHECK(pthread_mutex_lock(&s->checking) == 0 && pthread_mutex_lock(&s->checking) == EDEADLK);
  CHECK(pthread_mutex_lock(&s->recursive) == 0 && pthread_rwlock_wrlock(&s->rw) == 0);
  CHECK(pthread_rwlock_trywrlock(&s->rw) == EDEADLK);
  CHECK(pipe(fds) == 0);
  pid_t child = fork();
  CHECK(child >= 0);

  if (!child) {
    n = 100;
    close(fds[0]);
    CHECK(pthread_mutex_unlock(&s->checking) == EPERM);
    CHECK(pthread_mutex_trylock(&s->checking) == EBUSY && pthread_mutex_trylock(&s->recursive) == EBUSY);
    CHECK(pthread_rwlock_trywrlock(&s->rw) == EBUSY && pthread_rwlock_tryrdlock(&s->rw) == EBUSY);
    CHECK(write(fds[1], "", 1) == 1);
    CHECK(pthread_mutex_lock(&s->checking) == 0); /* waits for the parent */
    CHECK(pthread_mutex_unlock(&s->checking) == 0);
    n = 0;
    n = turns(s, 1);
    _exit(n ? 100 + n % 100 : 0);
  }

  close(fds[1]); /* the read ends when the child fails before its write */
  CHECK(read(fds[0], &c, 1) == 1);
  usleep(20000);
  CHECK(pthread_mutex_unlock(&s->checking) == 0);
  CHECK(pthread_mutex_unlock(&s->recursive) == 0 && pthread_rwlock_unlock(&s->rw) == 0);
  int e = turns(s, 0);
  CHECK(waitpid(child, &status, 0) == child);
  if (status)
    fprintf(stderr, "child: status %#x\n", status);
  CHECK(e == 0 && status == 0);
  CHECK(s->turn == 2 * Turns && s->adds == 4 * adds && s->writes == adds);
  return 0;
}
