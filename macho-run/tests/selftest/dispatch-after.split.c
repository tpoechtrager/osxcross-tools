//--- dispatch-after.c
// dispatch_after and dispatch_after_f (the work runs after the time, in the order of the times, on the given queue),
// dispatch_barrier_async_f on a serial queue, and that DISPATCH_TIME_FOREVER never runs. The expected output,
// dispatch-after.expected, is from macOS 26 (x86_64).
#include <dispatch/dispatch.h>
#include <stdio.h>
#include <time.h>

static dispatch_semaphore_t done;
static char order[16];
static int norder;

static double now(void) {
  struct timespec ts;

  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void mark(void* ctx) {
  order[norder++] = *(const char*)ctx;
  dispatch_semaphore_signal(done);
}

int main(void) {
  dispatch_queue_t q = dispatch_queue_create("selftest.after", NULL);
  double t0 = now();

  done = dispatch_semaphore_create(0);
  dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, 300 * NSEC_PER_MSEC), q, "c", mark);
  dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC), q, "a", mark);
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC), q, ^{ mark("b"); });
  dispatch_after_f(DISPATCH_TIME_FOREVER, q, "x", mark);
  for (int i = 0; i < 3; i++)
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
  double dt = now() - t0;
  printf("order %s, waited at least 0.3 s %d\n", order, dt >= 0.29);

  norder = 0;
  dispatch_async_f(q, "1", mark);
  dispatch_barrier_async_f(q, "2", mark);
  dispatch_async_f(q, "3", mark);
  for (int i = 0; i < 3; i++)
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
  order[norder] = 0;
  printf("serial with barrier %s\n", order);
  long r = dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC));
  printf("forever never ran %d\n", r != 0);
  return 0;
}
//--- dispatch-after.expected
order abc, waited at least 0.3 s 1
serial with barrier 123
forever never ran 1
