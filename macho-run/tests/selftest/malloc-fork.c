// fork from a thread that has used malloc, while other threads allocate and free all the time. The heap works in both
// processes, a child can start threads and fork again, and the blocks from before the fork are intact and can be freed.
// ROUNDS is the number of forks.
#include <errno.h>
#include <sys/wait.h>
#include <unistd.h>
#include "malloc-test.h"
#include "watchos-processes.h"

#define LIVE 200

static int stop;

static size_t size_of(unsigned k) {
  return 1 + k * 37 % 1100;
}

static void churn(unsigned owner, int rounds) {
  void* p[64];

  for (int i = 0; i < rounds; i++) {
    for (unsigned k = 0; k < 64; k++)
      p[k] = fill(alloc(size_of(k * 3)), size_of(k * 3), owner);
    for (unsigned k = 0; k < 64; k++) {
      CHECK(intact(p[k], size_of(k * 3), owner));
      release(p[k]);
    }
  }
}

static void* busy(void* arg) {
  while (!GET(stop))
    churn((unsigned)(uintptr_t)arg, 1);
  return NULL;
}

static void* a_while(void* arg) {
  churn((unsigned)(uintptr_t)arg, 5);
  return NULL;
}

/* A child of vfork uses the memory of its parent, also the cache of the thread. */
static void* vforks(void* arg) {
  int st;

  while (!GET(stop)) {
    churn(70, 1);

    pid_t pid = vfork();

    if (!pid) {
      churn(71, 1);
      _exit(0);
    }
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
      ;
    CHECK(pid > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0);
  }
  return arg;
}

static void reap(pid_t pid) {
  int st;
  pid_t r;

  while ((r = waitpid(pid, &st, 0)) < 0 && errno == EINTR)
    ;
  CHECK(r == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);
}

static void child(void** inherited, int depth) {
  pthread_t t[3];

  for (unsigned k = 0; k < LIVE; k++) {
    CHECK(intact(inherited[k], size_of(k), 50));
    release(inherited[k]);
  }
  churn(60, 3);
  heap_statistics();
  for (uintptr_t i = 0; i < 3; i++)
    CHECK(pthread_create(&t[i], NULL, a_while, (void*)(61 + i)) == 0);
  churn(64, 3);
  if (depth) {
    pid_t pid = fork();

    CHECK(pid >= 0);
    if (!pid) {
      churn(65, 3);
      _exit(0);
    }
    reap(pid);
  }
  for (int i = 0; i < 3; i++)
    CHECK(pthread_join(t[i], NULL) == 0);
  heap_statistics();
  _exit(0);
}

static void* forks(void* arg) {
  long rounds = setting("ROUNDS", 20);
  void* p[LIVE];

  for (long i = 0; i < rounds; i++) {
    for (unsigned k = 0; k < LIVE; k++)
      p[k] = fill(alloc(size_of(k)), size_of(k), 50);
    churn(51, 2); /* leaves free blocks in the cache of this thread */

    pid_t pid = fork();

    CHECK(pid >= 0);
    if (!pid)
      child(p, i % 4 == 0);
    churn(52, 2);
    for (unsigned k = 0; k < LIVE; k++) {
      CHECK(intact(p[k], size_of(k), 50));
      release(p[k]);
    }
    reap(pid);
  }
  return arg;
}

int main(void) {
  pthread_t t[6];

  own_caches();
  for (uintptr_t i = 0; i < 4; i++)
    CHECK(pthread_create(&t[i], NULL, busy, (void*)(i + 1)) == 0);
  CHECK(pthread_create(&t[4], NULL, forks, NULL) == 0);
  CHECK(pthread_create(&t[5], NULL, vforks, NULL) == 0);
  CHECK(pthread_join(t[4], NULL) == 0);
  SET(stop, 1);
  for (int i = 0; i < 6; i++)
    CHECK(i == 4 || pthread_join(t[i], NULL) == 0);
  heap_statistics();
  puts("malloc-fork: ok");
  return 0;
}
