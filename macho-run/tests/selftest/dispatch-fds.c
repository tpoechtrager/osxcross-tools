/* Read sources of libdispatch on more descriptors than the manager once polled (64), also with more than one call of
   poll takes in the manager (FD_SETSIZE), and cancelling some while others wait. poll itself takes as many entries as
   the limit of descriptors allows. */
#include <dispatch/dispatch.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <unistd.h>

#define CHECK(x) \
  do { \
    if (!(x)) { \
      printf("dispatch-fds: line %d failed\n", __LINE__); \
      exit(1); \
    } \
  } while (0)

#define MAX 1100

static int fds[MAX][2];
static dispatch_source_t src[MAX];
static int hits[MAX];
static dispatch_semaphore_t got, gone;

static int wait_for(dispatch_semaphore_t s) {
  return dispatch_semaphore_wait(s, dispatch_time(DISPATCH_TIME_NOW, 60 * NSEC_PER_SEC)) == 0;
}

/* Write one byte to every FIRST + i * STEP < N and wait for all their handlers. */
static void fire(int n, int first, int step) {
  int count = 0;
  for (int i = first; i < n; i += step) {
    CHECK(write(fds[i][1], "x", 1) == 1);
    count++;
  }
  while (count--)
    CHECK(wait_for(got));
}

static void run(int n) {
  dispatch_queue_t q = dispatch_queue_create("fds", 0);
  for (int i = 0; i < n; i++) {
    CHECK(pipe(fds[i]) == 0);
    hits[i] = 0;
    src[i] = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, (uintptr_t)fds[i][0], 0, q);
    CHECK(src[i] != 0);
    int fd = fds[i][0];
    int* hit = &hits[i];
    dispatch_source_set_event_handler(src[i], ^{
      char c;
      CHECK(read(fd, &c, 1) == 1);
      ++*hit;
      dispatch_semaphore_signal(got);
    });
    dispatch_source_set_cancel_handler(src[i], ^{
      dispatch_semaphore_signal(gone);
    });
    dispatch_resume(src[i]);
  }
  /* The first source is the last one of the manager's list. */
  fire(n, 0, n);
  fire(n, 0, 1);
  for (int i = 1; i < n; i += 2)
    dispatch_source_cancel(src[i]);
  for (int i = 1; i < n; i += 2)
    CHECK(wait_for(gone));
  for (int i = 1; i < n; i += 2) /* no handler runs after the cancel */
    CHECK(write(fds[i][1], "x", 1) == 1);
  fire(n, 0, 2);
  dispatch_sync(q, ^{});
  for (int i = 0; i < n; i++)
    CHECK(hits[i] == (i == 0 ? 3 : i % 2 ? 1 : 2));
  for (int i = 0; i < n; i += 2)
    dispatch_source_cancel(src[i]);
  for (int i = 0; i < n; i += 2)
    CHECK(wait_for(gone));
  for (int i = 0; i < n; i++) {
    dispatch_release(src[i]);
    close(fds[i][0]);
    close(fds[i][1]);
  }
  dispatch_release(q);
  printf("%d read sources: ok\n", n);
}

static void many_entries(void) {
  static struct pollfd p[5000];
  int fd[2];
  CHECK(pipe(fd) == 0);
  CHECK(write(fd[1], "x", 1) == 1);
  for (int i = 0; i < 5000; i++)
    p[i] = (struct pollfd){.fd = fd[0], .events = POLLIN};
  CHECK(poll(p, 5000, 0) == 5000);
  close(fd[0]);
  close(fd[1]);
  printf("poll of 5000 entries: ok\n");
}

int main(void) {
  struct rlimit rl;
  CHECK(getrlimit(RLIMIT_NOFILE, &rl) == 0);
  rl.rlim_cur = 8192;
  CHECK(setrlimit(RLIMIT_NOFILE, &rl) == 0);
  got = dispatch_semaphore_create(0);
  gone = dispatch_semaphore_create(0);
  run(65);
  run(MAX);
  many_entries();
  return 0;
}
