/* poll with a timeout on a pipe without data, while another thread runs: the call returns 0 after the timeout.
   Under Unicorn and green threads the loader lets the other threads run while poll waits. */
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

static volatile int stop;

static void* busy(void* arg) {
  (void)arg;
  while (!stop)
    usleep(1000);
  return NULL;
}

static double now(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9;
}

int main(void) {
  int fds[2];
  pthread_t t;

  if (pipe(fds) || pthread_create(&t, NULL, busy, NULL))
    return 1;
  struct pollfd p = {.fd = fds[0], .events = POLLIN};
  double t0 = now();
  int r = poll(&p, 1, 200);
  double dt = now() - t0;
  stop = 1;
  pthread_join(t, NULL);
  printf("poll: %d, revents %d, waited %s\n", r, p.revents, dt >= 0.19 ? "at least the timeout" : "too short");
  return r == 0 && dt >= 0.19 ? 0 : 2;
}
