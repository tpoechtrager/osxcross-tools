// A block on a global queue and the main thread write to the same variable. Only the block runs on a worker of
// libdispatch: under Unicorn there is one CPU, and with it one worker at a time.
#include <dispatch/dispatch.h>
#include <sched.h>
#include <stdio.h>

static int counter;
static int turn; // relaxed: orders nothing

static void waitFor(int value) {
  while (__atomic_load_n(&turn, __ATOMIC_RELAXED) < value)
    sched_yield();
}

int main(void) {
  dispatch_group_t group = dispatch_group_create();

  dispatch_group_async(group, dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
    counter++;
    __atomic_store_n(&turn, 1, __ATOMIC_RELAXED);
  });
  waitFor(1);
  counter++;
  dispatch_group_wait(group, DISPATCH_TIME_FOREVER);
  puts("done");
  return 0;
}
