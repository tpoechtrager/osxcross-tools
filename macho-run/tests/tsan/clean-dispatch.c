// Correct uses of libdispatch: no report.
#include <dispatch/dispatch.h>
#include <stdio.h>

static int serial, grouped, barrier, once, after, applied[64], handed;

int main(void) {
  dispatch_queue_t queue = dispatch_queue_create("serial", DISPATCH_QUEUE_SERIAL);
  dispatch_queue_t concurrent = dispatch_queue_create("concurrent", DISPATCH_QUEUE_CONCURRENT);
  dispatch_queue_t global = dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0);
  dispatch_group_t group = dispatch_group_create();
  dispatch_semaphore_t semaphore = dispatch_semaphore_create(0);

  for (int i = 0; i < 100; i++)
    dispatch_async(queue, ^{ serial++; });
  dispatch_sync(queue, ^{ serial++; });

  for (int i = 0; i < 20; i++)
    dispatch_group_async(group, global, ^{
      dispatch_sync(queue, ^{ grouped++; });
    });
  dispatch_group_wait(group, DISPATCH_TIME_FOREVER);

  for (int i = 0; i < 20; i++) {
    dispatch_async(concurrent, ^{
      if (barrier < 0)
        puts("wrong");
    });
    dispatch_barrier_async(concurrent, ^{ barrier++; });
  }
  dispatch_barrier_sync(concurrent, ^{ barrier++; });

  dispatch_async(global, ^{
    handed = 1;
    dispatch_semaphore_signal(semaphore);
  });
  dispatch_semaphore_wait(semaphore, DISPATCH_TIME_FOREVER);
  handed++;

  static dispatch_once_t token;
  dispatch_apply(64, global, ^(size_t i) {
    dispatch_once(&token, ^{ once++; });
    applied[i] = once;
  });
  int sum = 0;
  for (int i = 0; i < 64; i++)
    sum += applied[i];

  dispatch_group_enter(group);
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_MSEC), queue, ^{
    after = 1;
    dispatch_group_leave(group);
  });
  dispatch_group_notify(group, queue, ^{
    after++;
    dispatch_semaphore_signal(semaphore);
  });
  dispatch_semaphore_wait(semaphore, DISPATCH_TIME_FOREVER);

  dispatch_source_t timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, queue);
  __block int ticks = 0;
  dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, 0), NSEC_PER_MSEC, 0);
  dispatch_source_set_event_handler(timer, ^{
    if (++ticks == 3)
      dispatch_source_cancel(timer);
  });
  dispatch_source_set_cancel_handler(timer, ^{ dispatch_semaphore_signal(semaphore); });
  dispatch_resume(timer);
  dispatch_semaphore_wait(semaphore, DISPATCH_TIME_FOREVER);

  printf("%d %d %d %d %d %d %d\n", serial, grouped, barrier, handed, sum, after, ticks);
  return 0;
}
