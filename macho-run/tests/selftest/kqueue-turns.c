/* A thread that calls kevent for a timer of 1 ms again and again must not keep the main thread from running when the
   threads take turns on one CPU. */
#include <pthread.h>
#include <sys/event.h>
#include <unistd.h>

static volatile int stop, ticks;

static void* wait_for_ticks(void* arg) {
  struct kevent e;
  int q = kqueue();

  EV_SET(&e, 1, EVFILT_TIMER, EV_ADD, 0, 1, 0);
  if (q < 0 || kevent(q, &e, 1, 0, 0, 0))
    return 0;
  while (!stop)
    ticks += kevent(q, 0, 0, &e, 1, 0) == 1;
  return arg;
}

int main(void) {
  pthread_t t;
  void* result;

  if (pthread_create(&t, 0, wait_for_ticks, &t))
    return 1;
  for (int i = 0; i < 20; i++)
    usleep(1000);
  while (ticks < 3)
    usleep(1000);
  stop = 1;
  return pthread_join(t, &result) || !result ? 2 : 0;
}
