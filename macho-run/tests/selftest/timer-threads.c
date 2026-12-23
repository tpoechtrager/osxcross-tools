/* A timer of a few milliseconds neither stops a program that creates threads all the time nor gets lost, and
   pthread_kill reaches a thread that computes and has made no system call, at once. The exit code is the number of the
   first check that fails. */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static int n;
#define CHECK(c)                                                                                                       \
  do {                                                                                                                 \
    n++;                                                                                                               \
    if (!(c)) {                                                                                                        \
      fprintf(stderr, "check %d: %s (line %d)\n", n, #c, __LINE__);                                                    \
      return n;                                                                                                        \
    }                                                                                                                  \
  } while (0)

enum { Rounds = 150, Threads = 6, Adds = 20, Own = 2000, Kills = 50 };
static volatile int cell, alarms, users, stop;

static double now(void) {
  struct timeval t;
  gettimeofday(&t, NULL);
  return (double)t.tv_sec + (double)t.tv_usec / 1e6;
}

static void on_alarm(int sig) {
  (void)sig;
  __sync_fetch_and_add(&alarms, 1);
  __sync_fetch_and_add(&cell, 1);
}

static void on_user(int sig) {
  (void)sig;
  users++;
}

static void* adds(void* arg) {
  int i;
  for (i = 0; i < Adds; i++)
    __sync_fetch_and_add(&cell, 1);
  return arg;
}

static void* computes(void* arg) {
  while (!stop)
    ;
  return arg;
}

int main(void) {
  struct itimerval it = {{0, 3000}, {0, 3000}}, off = {{0, 0}, {0, 0}};
  struct sigaction a;
  pthread_t t[Threads];
  double start = now();
  int i, k;

  memset(&a, 0, sizeof(a));
  a.sa_flags = SA_RESTART;
  a.sa_handler = on_alarm;
  CHECK(sigaction(SIGALRM, &a, NULL) == 0);
  CHECK(setitimer(ITIMER_REAL, &it, NULL) == 0);
  for (k = 0; k < Rounds; k++) {
    for (i = 0; i < Threads; i++)
      CHECK(pthread_create(&t[i], NULL, adds, NULL) == 0);
    for (i = 0; i < Own; i++)
      __sync_fetch_and_add(&cell, 1);
    for (i = 0; i < Threads; i++)
      CHECK(pthread_join(t[i], NULL) == 0);
    CHECK(now() - start < 30);
  }
  CHECK(setitimer(ITIMER_REAL, &off, NULL) == 0);
  usleep(20000);
  CHECK(cell == Rounds * (Threads * Adds + Own) + alarms);
  CHECK(alarms > 0);

  a.sa_handler = on_user;
  CHECK(sigaction(SIGUSR1, &a, NULL) == 0);
  CHECK(pthread_create(&t[0], NULL, computes, NULL) == 0);
  usleep(10000);
  for (k = 0; k < Kills; k++) {
    start = now();
    CHECK(pthread_kill(t[0], SIGUSR1) == 0);
    while (users == k && now() - start < 2)
      for (i = 0; i < 1000; i++) /* outside the C library most of the time */
        __sync_fetch_and_add(&cell, 1);
    CHECK(users == k + 1);
  }
  stop = 1;
  CHECK(pthread_join(t[0], NULL) == 0);
  return 0;
}
