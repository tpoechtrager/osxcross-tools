/* A thread that waits for a lock of the C library has a signal to take, and all other threads block it: the loader
   tries again and again. It must not leave a signal of the host queued every time (SigQ of /proc/self/status, which
   counts the queued signals of all processes of the user). Needs a Linux host. */
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "watchos-processes.h"

static atomic_int taken, held;
static atomic_int locking;
static FILE* stream;

static void onSignal(int s) {
  (void)s;
  atomic_fetch_add(&taken, 1);
}

static long queued(void) {
  char text[4096];
  int fd = open("/proc/self/status", O_RDONLY);
  if (fd < 0)
    return -1;
  const ssize_t got = read(fd, text, sizeof text - 1);
  close(fd);
  if (got <= 0)
    return -1;
  text[got] = 0;
  const char* p = strstr(text, "SigQ:");
  return p ? atol(p + 5) : -1;
}

static void* waiter(void* arg) {
  sigset_t s;
  (void)arg;
  sigemptyset(&s);
  sigaddset(&s, SIGUSR1);
  pthread_sigmask(SIG_UNBLOCK, &s, 0);
  atomic_store(&locking, 1);
  flockfile(stream);
  funlockfile(stream);
  return 0;
}

int main(void) {
  sigset_t all;
  struct sigaction sa;
  pthread_t t;

  if (queued() < 0) {
    puts("limit sigq: no SigQ in /proc/self/status");
    return 0;
  }
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = onSignal;
  sigaction(SIGUSR1, &sa, 0);
  sigfillset(&all);
  pthread_sigmask(SIG_BLOCK, &all, 0);
  stream = fopen("/dev/null", "w");
  flockfile(stream);
  if (!stream || pthread_create(&t, 0, waiter, 0))
    return 2;
  while (!atomic_load(&locking))
    usleep(1000);
  usleep(100000);
  const pid_t pid = fork(); /* a signal from another process */
  if (pid == 0) {
    kill(getppid(), SIGUSR1);
    _exit(0);
  }
  usleep(200000);
  const long before = queued();
  usleep(1500000);
  const long after = queued();
  funlockfile(stream);
  pthread_join(t, 0);
  if (atomic_load(&taken) != 1) {
    printf("handler ran %d times\n", atomic_load(&taken));
    return 3;
  }
  if (after - before > 300) {
    printf("queued signals grew from %ld to %ld\n", before, after);
    return 4;
  }
  puts("sigq: ok");
  return 0;
}
