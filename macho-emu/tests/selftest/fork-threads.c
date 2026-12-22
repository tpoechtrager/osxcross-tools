/* fork in a program with threads: only the calling thread exists in the child, the locks of the C library are free
   there although other threads use them all the time, and the thread can use threads itself. The values that the child
   sees were taken on macOS 26. The exit code is the number of the first check that fails. */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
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

static pthread_t main_thread;
static pthread_mutex_t mine = PTHREAD_MUTEX_INITIALIZER, guarded = PTHREAD_MUTEX_INITIALIZER;
static pthread_key_t key;
static volatile int stop;
static volatile unsigned long counters[4];
static int guarded_a, guarded_b;
static char order[16];

static void note(char c) {
  size_t l = strlen(order);
  if (l < sizeof(order) - 1)
    order[l] = c;
}
static void prepare1(void) {
  note('p');
  pthread_mutex_lock(&guarded);
}
static void parent1(void) {
  pthread_mutex_unlock(&guarded);
  note('a');
}
static void child1(void) {
  pthread_mutex_unlock(&guarded);
  note('c');
}
static void prepare2(void) {
  note('P');
}
static void parent2(void) {
  note('A');
}
static void child2(void) {
  note('C');
}

static void* busy(void* arg) {
  long k = (long)arg;

  while (!stop) {
    char buf[64], *p = malloc(16 + (counters[k] * 37) % 5000);
    snprintf(buf, sizeof(buf), "%ld %f", k, 1.5);
    p[0] = buf[0];
    free(p);
    if (counters[k] % 100 == 0 && counters[k] < 100000) /* every call may allocate memory for good */
      setenv("FORK_THREADS", buf, 1);
    pthread_mutex_lock(&guarded);
    guarded_a++;
    guarded_b++;
    pthread_mutex_unlock(&guarded);
    counters[k]++;
  }
  return NULL;
}

static void* add(void* arg) {
  return (void*)((long)arg + 1);
}

static int child(pthread_t self) {
  sigset_t set;
  pthread_t t;
  void* r;

  CHECK(pthread_equal(pthread_self(), self) && pthread_main_np() == 0);
  CHECK(pthread_getspecific(key) == (void*)42);
  CHECK(!strcmp(order, "PpcC"));
  CHECK(guarded_a == guarded_b);
  CHECK(pthread_kill(main_thread, 0) == ESRCH);
  CHECK(pthread_sigmask(SIG_SETMASK, NULL, &set) == 0 && sigismember(&set, SIGUSR2));
  CHECK(pthread_mutex_unlock(&mine) == 0 && pthread_mutex_lock(&mine) == 0);

  unsigned long before = counters[0] + counters[1] + counters[2] + counters[3];
  struct timespec ts = {0, 2000000};
  nanosleep(&ts, NULL);
  CHECK(before == counters[0] + counters[1] + counters[2] + counters[3]);

  for (int i = 0; i < 200; i++) {
    void* p = malloc(16 + i * 40);
    CHECK(p);
    free(p);
  }
  char buf[32];
  CHECK(snprintf(buf, sizeof(buf), "%.2f", 2.25) == 4 && setenv("FORK_THREADS", "child", 1) == 0);
  CHECK(!strcmp(getenv("FORK_THREADS"), "child"));

  for (long i = 0; i < 4; i++) {
    CHECK(pthread_create(&t, NULL, add, (void*)i) == 0);
    CHECK(pthread_join(t, &r) == 0 && r == (void*)(i + 1));
  }
  return 60;
}

static void* leave(void* arg) {
  (void)arg;
  if (fork() == 0)
    pthread_exit((void*)5); /* the last thread of the child: its status is 0 */
  return NULL;
}

static void* forker(void* arg) {
  int rounds = *(int*)arg, st;
  sigset_t set;

  pthread_setspecific(key, (void*)42);
  sigemptyset(&set);
  sigaddset(&set, SIGUSR2);
  pthread_sigmask(SIG_BLOCK, &set, NULL);
  pthread_mutex_lock(&mine);

  for (int i = 0; i < rounds; i++) {
    memset(order, 0, sizeof(order));
    pid_t pid = fork();
    if (pid == 0) {
      n = 0;
      _exit(child(pthread_self()));
    }
    if (pid < 0 || strcmp(order, "PpaA"))
      return "fork";
    if (waitpid(pid, &st, 0) != pid || !WIFEXITED(st) || WEXITSTATUS(st) != 60) {
      fprintf(stderr, "round %d: status %#x\n", i, st);
      return "child";
    }
  }
  pthread_mutex_unlock(&mine);
  return NULL;
}

/* Several threads fork at the same time. */
static void* many(void* arg) {
  int rounds = *(int*)arg, st;

  for (int i = 0; i < rounds; i++) {
    volatile int local = i;
    pid_t pid = fork();
    if (pid == 0) {
      free(malloc(1000));
      _exit(local & 63);
    }
    if (pid < 0)
      return "fork";
    if (waitpid(pid, &st, 0) != pid || !WIFEXITED(st) || WEXITSTATUS(st) != (i & 63))
      return "status";
  }
  return NULL;
}

int main(void) {
  const char* r = getenv("ROUNDS");
  int rounds = r ? atoi(r) : 10, st;
  pthread_t b[4], f[8], l;
  void* res;

  main_thread = pthread_self();
  CHECK(pthread_key_create(&key, NULL) == 0);
  CHECK(pthread_atfork(prepare1, parent1, child1) == 0 && pthread_atfork(prepare2, parent2, child2) == 0);
  for (long i = 0; i < 4; i++)
    CHECK(pthread_create(&b[i], NULL, busy, (void*)i) == 0);
  CHECK(pthread_create(&f[0], NULL, forker, &rounds) == 0 && pthread_join(f[0], &res) == 0);
  CHECK(res == NULL);

  for (int i = 0; i < 4; i++) { /* the threads of the parent go on */
    unsigned long c = counters[i];
    for (int k = 0; k < 5000 && counters[i] == c; k++)
      usleep(1000);
    CHECK(counters[i] != c);
  }

  for (int i = 0; i < 8; i++)
    CHECK(pthread_create(&f[i], NULL, many, &rounds) == 0);
  for (int i = 0; i < 8; i++)
    CHECK(pthread_join(f[i], &res) == 0 && res == NULL);

  CHECK(pthread_create(&l, NULL, leave, NULL) == 0 && pthread_join(l, NULL) == 0);
  CHECK(wait(&st) > 0 && st == 0);

  stop = 1;
  for (int i = 0; i < 4; i++)
    CHECK(pthread_join(b[i], NULL) == 0);
  CHECK(waitpid(-1, &st, 0) == -1 && errno == ECHILD);
  puts("fork-threads: ok");
  return 0;
}
