// A thread that raises one signal after another does not keep the other threads from running. The handler sets no flag
// for them: only the scheduler can let the main thread continue.
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

static atomic_int stop, mode, raised;
static volatile sig_atomic_t taken;

static void handler(int sig) {
  (void)sig;
  taken++;
}

static double now(void) {
  struct timeval tv;

  gettimeofday(&tv, NULL);
  return tv.tv_sec + tv.tv_usec / 1e6;
}

// Ends after 5 s, so that a starved main thread gets the CPU and reports it.
static void *raiser(void *arg) {
  const double end = now() + 5;

  (void)arg;

  while (!stop) {
    switch (mode) {
    case 0: raise(SIGUSR1); break;
    case 1: pthread_kill(pthread_self(), SIGUSR1); break;
    default: kill(getpid(), SIGUSR1); break;
    }

    raised++;

    if (!(raised & 63) && now() > end)
      return (void*)1;
  }

  return NULL;
}

int main(void) {
  static const char *const names[] = {"raise", "pthread_kill", "kill"};

  signal(SIGUSR1, handler);

  for (int m = 0; m < 3; m++) {
    pthread_t t;
    void *late = NULL;

    mode = m;
    stop = 0;

    if (pthread_create(&t, NULL, raiser, NULL))
      return 1;

    for (int i = 0; i < 10; i++)
      usleep(1000);

    stop = 1;
    pthread_join(t, &late);

    if (late) {
      printf("raise-yields: %s kept the other thread from running\n", names[m]);
      return 2;
    }
  }

  puts(taken ? "raise-yields: ok" : "raise-yields: no signal");
  return !taken;
}
