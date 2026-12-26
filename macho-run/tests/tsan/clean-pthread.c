// Correct uses of the calls that order threads: no report.
#include <os/lock.h>
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>

enum { Threads = 4, Rounds = 500 };

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t filled = PTHREAD_COND_INITIALIZER, emptied = PTHREAD_COND_INITIALIZER;
static pthread_rwlock_t rwlock = PTHREAD_RWLOCK_INITIALIZER;
static os_unfair_lock unfair = OS_UNFAIR_LOCK_INIT;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static int slot, full, sum, table[8], underUnfair, initialized, passed;
static int ends[2];

static void initialize(void) {
  initialized = 1;
}

static void *produce(void *arg) {
  for (int i = 1; i <= Rounds; i++) {
    pthread_mutex_lock(&mutex);
    while (full)
      pthread_cond_wait(&emptied, &mutex);
    slot = i;
    full = 1;
    pthread_cond_signal(&filled);
    pthread_mutex_unlock(&mutex);
  }
  return arg;
}

static void *consume(void *arg) {
  for (int i = 1; i <= Rounds; i++) {
    pthread_mutex_lock(&mutex);
    while (!full)
      pthread_cond_wait(&filled, &mutex);
    sum += slot;
    full = 0;
    pthread_cond_signal(&emptied);
    pthread_mutex_unlock(&mutex);
  }
  return arg;
}

static void *work(void *arg) {
  int seen = 0;
  pthread_once(&once, initialize);
  for (int i = 0; i < Rounds; i++) {
    if (i % 10) {
      pthread_rwlock_rdlock(&rwlock);
      seen += table[i % 8];
    } else {
      pthread_rwlock_wrlock(&rwlock);
      table[i % 8] += initialized;
    }
    pthread_rwlock_unlock(&rwlock);
    os_unfair_lock_lock(&unfair);
    underUnfair++;
    os_unfair_lock_unlock(&unfair);
  }
  return seen < 0 ? 0 : arg;
}

static void *receive(void *arg) {
  char c;
  if (read(ends[0], &c, 1) == 1)
    passed++;
  return arg;
}

int main(void) {
  pthread_t t[Threads + 3];
  pipe(ends);
  pthread_create(&t[0], 0, produce, 0);
  pthread_create(&t[1], 0, consume, 0);
  pthread_create(&t[2], 0, receive, 0);
  for (int i = 0; i < Threads; i++)
    pthread_create(&t[3 + i], 0, work, 0);
  passed = 1;
  write(ends[1], "x", 1);
  for (int i = 0; i < Threads + 3; i++)
    pthread_join(t[i], 0);
  int entries = 0;
  for (int i = 0; i < 8; i++)
    entries += table[i];
  printf("sum %d, table %d, unfair %d, passed %d\n", sum, entries, underUnfair, passed);
  return 0;
}
