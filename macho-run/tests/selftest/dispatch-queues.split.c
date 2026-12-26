//--- dispatch-queues.c
/* libdispatch beyond the pool: serial and concurrent queues with barriers, target queues, suspension, queue
   specific data, dispatch_after, timer, data and read sources, groups, block objects, dispatch_data, dispatch_read
   and the main queue with dispatch_main. The output is that of macOS 26 (dispatch-queues.expected). Needs
   -fblocks. */
#include <Block.h>
#include <dispatch/dispatch.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* The iPhoneOS 11.4 SDK (armv7, armv7s) has no DISPATCH_APPLY_AUTO. */
#ifndef DISPATCH_APPLY_AUTO
#define DISPATCH_APPLY_AUTO dispatch_get_global_queue(0, 0)
#endif

static int failures;
#define CHECK(c)                                     \
  do {                                               \
    if (!(c)) {                                      \
      printf("FAIL line %d: %s\n", __LINE__, #c);    \
      failures++;                                    \
    }                                                \
  } while (0)

static void serial_order(void) {
  dispatch_queue_t q = dispatch_queue_create("test.serial", DISPATCH_QUEUE_SERIAL);
  __block int next = 0, bad = 0;
  for (int i = 0; i < 200; i++)
    dispatch_async(q, ^{
      if (next++ != i)
        bad++;
    });
  dispatch_sync(q, ^{});
  printf("serial: %d blocks, %d out of order\n", next, bad);
  printf("serial: label %s\n", dispatch_queue_get_label(q));
  dispatch_release(q);
}

static void barrier(void) {
  dispatch_queue_t q = dispatch_queue_create("test.concurrent", DISPATCH_QUEUE_CONCURRENT);
  static atomic_int before, after;
  __block int seen_before = -1, seen_after = -1;
  for (int i = 0; i < 20; i++)
    dispatch_async(q, ^{
      usleep(1000);
      atomic_fetch_add(&before, 1);
    });
  dispatch_barrier_async(q, ^{
    seen_before = atomic_load(&before);
    seen_after = atomic_load(&after);
  });
  for (int i = 0; i < 20; i++)
    dispatch_async(q, ^{
      atomic_fetch_add(&after, 1);
    });
  dispatch_barrier_sync(q, ^{});
  printf("barrier: saw %d before and %d after, %d after in total\n", seen_before, seen_after, atomic_load(&after));
  dispatch_release(q);
}

static void target_and_suspend(void) {
  dispatch_queue_t base = dispatch_queue_create("test.base", DISPATCH_QUEUE_SERIAL);
  dispatch_queue_t a = dispatch_queue_create("test.a", DISPATCH_QUEUE_SERIAL);
  dispatch_queue_t b = dispatch_queue_create("test.b", DISPATCH_QUEUE_SERIAL);
  dispatch_set_target_queue(a, base);
  dispatch_set_target_queue(b, base);
  __block int running = 0, overlap = 0;
  for (int i = 0; i < 50; i++) {
    dispatch_async(i & 1 ? a : b, ^{
      if (running++)
        overlap++;
      usleep(100);
      running--;
    });
  }
  dispatch_sync(a, ^{});
  dispatch_sync(b, ^{});
  printf("target: %d overlaps on one base queue\n", overlap);

  __block int ran = 0;
  dispatch_suspend(a);
  dispatch_async(a, ^{
    ran = 1;
  });
  usleep(20000);
  printf("suspend: ran %d while suspended\n", ran);
  dispatch_resume(a);
  dispatch_sync(a, ^{});
  printf("suspend: ran %d after resume\n", ran);
  dispatch_release(a);
  dispatch_release(b);
  dispatch_release(base);
}

static int key1, key2;

static void specific(void) {
  dispatch_queue_t q = dispatch_queue_create("test.specific", NULL);
  dispatch_queue_t t = dispatch_queue_create("test.specific-target", NULL);
  dispatch_queue_set_specific(t, &key1, "on target", NULL);
  dispatch_queue_set_specific(q, &key2, "on queue", NULL);
  dispatch_set_target_queue(q, t);
  printf("specific: get %s\n", (char*)dispatch_queue_get_specific(q, &key2));
  printf("specific: get of the target key on q %s\n", dispatch_queue_get_specific(q, &key1) ? "found" : "NULL");
  dispatch_sync(q, ^{
    printf("specific: in block %s, %s, label %s\n", (char*)dispatch_get_specific(&key2), (char*)dispatch_get_specific(&key1),
           dispatch_queue_get_label(DISPATCH_CURRENT_QUEUE_LABEL));
  });
  printf("specific: outside %s\n", dispatch_get_specific(&key2) ? "found" : "NULL");
  dispatch_release(q);
  dispatch_release(t);
}

static void after_and_timer(void) {
  dispatch_queue_t q = dispatch_queue_create("test.after", NULL);
  static char order[8];
  __block int n = 0;
  dispatch_group_t g = dispatch_group_create();
  static const int delays[3] = {180, 60, 120};
  /* One base for the three deadlines: a loaded host can take longer for a call than the delays differ, and the order
     is that of the deadlines. */
  dispatch_time_t base = dispatch_time(DISPATCH_TIME_NOW, 0);
  for (int i = 0; i < 3; i++) {
    dispatch_group_enter(g);
    dispatch_after(dispatch_time(base, delays[i] * NSEC_PER_MSEC), q, ^{
      order[n++] = (char)('0' + delays[i] / 60);
      dispatch_group_leave(g);
    });
  }
  CHECK(dispatch_group_wait(g, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)) == 0);
  order[n] = 0;
  printf("after: fired in the order %s\n", order);

  dispatch_source_t t = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, q);
  __block int fires = 0;
  dispatch_group_enter(g);
  dispatch_source_set_timer(t, dispatch_time(DISPATCH_TIME_NOW, 0), 10 * NSEC_PER_MSEC, 0);
  dispatch_source_set_event_handler(t, ^{
    if (++fires == 5)
      dispatch_source_cancel(t);
  });
  dispatch_source_set_cancel_handler(t, ^{
    printf("timer: cancelled after %d fires, testcancel %ld\n", fires, dispatch_source_testcancel(t));
    dispatch_group_leave(g);
  });
  dispatch_resume(t);
  CHECK(dispatch_group_wait(g, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)) == 0);
  dispatch_release(t);
  dispatch_release(g);
  dispatch_release(q);
}

static void data_and_read_sources(void) {
  dispatch_queue_t q = dispatch_queue_create("test.sources", NULL);
  dispatch_group_t g = dispatch_group_create();

  dispatch_source_t add = dispatch_source_create(DISPATCH_SOURCE_TYPE_DATA_ADD, 0, 0, q);
  __block unsigned long total = 0;
  dispatch_source_set_event_handler(add, ^{
    total += dispatch_source_get_data(add);
  });
  dispatch_resume(add);
  for (int i = 1; i <= 100; i++)
    dispatch_source_merge_data(add, (unsigned long)i);
  usleep(20000);
  dispatch_sync(q, ^{});
  printf("data add: total %lu\n", total);
  dispatch_source_cancel(add);
  dispatch_release(add);

  static int fds[2];
  CHECK(pipe(fds) == 0);
  dispatch_source_t rd = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, (uintptr_t)fds[0], 0, q);
  static char got[64];
  __block size_t len = 0;
  dispatch_group_enter(g);
  dispatch_source_set_event_handler(rd, ^{
    size_t est = dispatch_source_get_data(rd);
    ssize_t r = read(fds[0], got + len, sizeof(got) - 1 - len);
    if (r > 0)
      len += (size_t)r;
    if (r <= 0 || len >= 11) {
      printf("read source: estimate %s, read \"%.*s\"\n", est >= 1 ? ">= 1" : "0", (int)len, got);
      dispatch_source_cancel(rd);
    }
  });
  dispatch_source_set_cancel_handler(rd, ^{
    close(fds[0]);
    dispatch_group_leave(g);
  });
  dispatch_resume(rd);
  usleep(10000);
  CHECK(write(fds[1], "hello world", 11) == 11);
  CHECK(dispatch_group_wait(g, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)) == 0);
  close(fds[1]);
  dispatch_release(rd);
  dispatch_release(g);
  dispatch_release(q);
}

static void groups_and_semaphores(void) {
  dispatch_group_t g = dispatch_group_create();
  dispatch_semaphore_t s = dispatch_semaphore_create(0);
  dispatch_queue_t gq = dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0);
  dispatch_group_async(g, gq, ^{
    dispatch_semaphore_wait(s, DISPATCH_TIME_FOREVER);
  });
  printf("group: wait with timeout %s\n", dispatch_group_wait(g, dispatch_time(DISPATCH_TIME_NOW, 20 * NSEC_PER_MSEC)) ? "timed out" : "returned 0");
  dispatch_semaphore_signal(s);
  printf("group: wait forever returned %ld\n", dispatch_group_wait(g, DISPATCH_TIME_FOREVER));
  printf("semaphore: wait with timeout %s\n", dispatch_semaphore_wait(s, dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_MSEC)) ? "timed out" : "returned 0");
  printf("semaphore: signal without waiter %ld\n", dispatch_semaphore_signal(s));
  printf("semaphore: wait now %ld\n", dispatch_semaphore_wait(s, DISPATCH_TIME_NOW));
  dispatch_release(s);
  dispatch_release(g);

  static dispatch_once_t once;
  static int once_count;
  dispatch_apply(100, gq, ^(size_t i) {
    (void)i;
    dispatch_once(&once, ^{
      once_count++;
    });
  });
  printf("once: ran %d time(s)\n", once_count);
  __block atomic_long sum = 0;
  dispatch_apply(1000, DISPATCH_APPLY_AUTO, ^(size_t i) {
    atomic_fetch_add(&sum, (long)i);
  });
  printf("apply: sum %ld\n", (long)atomic_load(&sum));
}

static void block_objects(void) {
  dispatch_queue_t q = dispatch_queue_create("test.blocks", NULL);
  __block int ran = 0;
  dispatch_block_t b = dispatch_block_create(0, ^{
    usleep(10000);
    ran++;
  });
  dispatch_async(q, b);
  printf("block: wait returned %ld, ran %d\n", dispatch_block_wait(b, DISPATCH_TIME_FOREVER), ran);
  dispatch_block_t c = dispatch_block_create(0, ^{
    ran += 10;
  });
  dispatch_block_cancel(c);
  printf("block: testcancel %ld\n", dispatch_block_testcancel(c));
  dispatch_async(q, c);
  dispatch_sync(q, ^{});
  printf("block: cancelled block ran %s\n", ran == 1 ? "no" : "yes");
  dispatch_group_t g = dispatch_group_create();
  dispatch_group_enter(g);
  dispatch_block_t d = dispatch_block_create(0, ^{
    ran += 100;
  });
  dispatch_block_notify(d, q, ^{
    printf("block: notify after the block, ran %d\n", ran);
    dispatch_group_leave(g);
  });
  dispatch_async(q, d);
  dispatch_group_wait(g, DISPATCH_TIME_FOREVER);
  Block_release(b);
  Block_release(c);
  Block_release(d);
  dispatch_release(g);
  dispatch_release(q);
}

static void data_objects(void) {
  dispatch_data_t a = dispatch_data_create("hello ", 6, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
  dispatch_data_t b = dispatch_data_create("world", 5, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
  dispatch_data_t c = dispatch_data_create_concat(a, b);
  __block int regions = 0;
  dispatch_data_apply(c, ^bool(dispatch_data_t region, size_t offset, const void* buf, size_t size) {
    (void)region;
    (void)buf;
    printf("data: region at %zu, %zu bytes\n", offset, size);
    regions++;
    return true;
  });
  const void* p;
  size_t n;
  dispatch_data_t m = dispatch_data_create_map(c, &p, &n);
  printf("data: size %zu, map \"%.*s\", %d regions\n", dispatch_data_get_size(c), (int)n, (const char*)p, regions);
  dispatch_data_t s = dispatch_data_create_subrange(c, 4, 4);
  const void* sp;
  size_t sn;
  dispatch_data_t sm = dispatch_data_create_map(s, &sp, &sn);
  printf("data: subrange \"%.*s\", empty size %zu\n", (int)sn, (const char*)sp, dispatch_data_get_size(dispatch_data_empty));
  dispatch_release(sm);
  dispatch_release(s);
  dispatch_release(m);
  dispatch_release(c);
  dispatch_release(b);
  dispatch_release(a);
}

static void read_io(void) {
  int fds[2];
  CHECK(pipe(fds) == 0);
  CHECK(write(fds[1], "through dispatch_read", 21) == 21);
  close(fds[1]);
  dispatch_queue_t q = dispatch_queue_create("test.io", NULL);
  dispatch_semaphore_t done = dispatch_semaphore_create(0);
  dispatch_read(fds[0], 100, q, ^(dispatch_data_t data, int error) {
    const void* p;
    size_t n;
    dispatch_data_t m = dispatch_data_create_map(data, &p, &n);
    printf("dispatch_read: error %d, \"%.*s\"\n", error, (int)n, (const char*)p);
    dispatch_release(m);
    dispatch_semaphore_signal(done);
  });
  CHECK(dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)) == 0);
  close(fds[0]);
  dispatch_release(done);
  dispatch_release(q);
}

int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  serial_order();
  barrier();
  target_and_suspend();
  specific();
  after_and_timer();
  data_and_read_sources();
  groups_and_semaphores();
  block_objects();
  data_objects();
  read_io();

  // The main queue runs once main gives the thread to dispatch_main.
  __block int main_ran = 0;
  dispatch_async(dispatch_get_main_queue(), ^{
    main_ran = 1;
    printf("main queue: label %s\n", dispatch_queue_get_label(DISPATCH_CURRENT_QUEUE_LABEL));
  });
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
    printf("main queue: after, first block ran %d\n", main_ran);
    printf("%s\n", failures ? "dispatch-queues: FAILED" : "dispatch-queues: ok");
    exit(failures ? 1 : 0);
  });
  printf("main: before dispatch_main, ran %d\n", main_ran);
  dispatch_main();
}
//--- dispatch-queues.expected
serial: 200 blocks, 0 out of order
serial: label test.serial
barrier: saw 20 before and 0 after, 20 after in total
target: 0 overlaps on one base queue
suspend: ran 0 while suspended
suspend: ran 1 after resume
specific: get on queue
specific: get of the target key on q NULL
specific: in block on queue, on target, label test.specific
specific: outside NULL
after: fired in the order 123
timer: cancelled after 5 fires, testcancel 1
data add: total 5050
read source: estimate >= 1, read "hello world"
group: wait with timeout timed out
group: wait forever returned 0
semaphore: wait with timeout timed out
semaphore: signal without waiter 0
semaphore: wait now 0
once: ran 1 time(s)
apply: sum 499500
block: wait returned 0, ran 1
block: testcancel 1
block: cancelled block ran no
block: notify after the block, ran 101
data: region at 0, 6 bytes
data: region at 6, 5 bytes
data: size 11, map "hello world", 2 regions
data: subrange "o wo", empty size 0
dispatch_read: error 0, "through dispatch_read"
main: before dispatch_main, ran 0
main queue: label com.apple.main-thread
main queue: after, first block ran 1
dispatch-queues: ok
