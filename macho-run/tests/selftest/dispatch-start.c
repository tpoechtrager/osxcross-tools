// libdispatch in a dyld-linked program, from a constructor on: its initializer is one of the runtime, which run before
// those of the program. The exit code is the number of the first check that fails. Needs -fblocks.
#include <dispatch/dispatch.h>

static int in_constructor = 1, in_main;

static int async_runs(int* ran) {
  dispatch_semaphore_t done = dispatch_semaphore_create(0);
  dispatch_time_t limit = dispatch_time(DISPATCH_TIME_NOW, 20 * (int64_t)NSEC_PER_SEC);

  dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
    *ran = 1;
    dispatch_semaphore_signal(done);
  });
  return dispatch_semaphore_wait(done, limit) == 0 && *ran;
}

__attribute__((constructor)) static void at_start(void) {
  static int ran;

  in_constructor = async_runs(&ran) ? 0 : 1;
}

int main(void) {
  dispatch_time_t now = dispatch_time(DISPATCH_TIME_NOW, 0);

  if (in_constructor != 0)
    return 1;
  if (now == 0 || dispatch_time(now, NSEC_PER_SEC) <= now)
    return 2;
  if (!async_runs(&in_main))
    return 3;
  return 0;
}
