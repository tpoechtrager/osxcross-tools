// open fails with EMFILE while the program has no descriptor left, also when another thread makes the loader open
// descriptors of its own meanwhile.
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <unistd.h>

static volatile int stop;

static void* nothing(void* arg) {
  return arg;
}

static void* start_threads(void* arg) {
  while (!stop) {
    pthread_t t;
    if (pthread_create(&t, 0, nothing, 0) == 0)
      pthread_join(t, 0);
  }
  return arg;
}

int main(void) {
  struct rlimit r;
  int rounds = getenv("ROUNDS") ? atoi(getenv("ROUNDS")) : 100000, above = 0;
  pthread_t t;

  if (getrlimit(RLIMIT_NOFILE, &r))
    return 1;
  r.rlim_cur = 40;
  if (setrlimit(RLIMIT_NOFILE, &r))
    return 2;
  while (open("/dev/null", O_RDONLY) >= 0)
    ;
  if (errno != EMFILE)
    return 3;
  if (pthread_create(&t, 0, start_threads, 0))
    return 4;

  for (int i = 0; i < rounds; i++) {
    int fd = open("/dev/null", O_RDONLY);
    if (fd >= 0) {
      above++;
      close(fd);
    } else if (errno != EMFILE) {
      return 5;
    }
  }

  stop = 1;
  pthread_join(t, 0);
  if (above)
    fprintf(stderr, "%d of %d calls returned a descriptor above the limit\n", above, rounds);
  return above ? 6 : 0;
}
