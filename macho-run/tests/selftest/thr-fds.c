/* Descriptors that the loader opens for itself while other threads run (a lookup of a name, the clock of
   ITIMER_VIRTUAL) must not take numbers that the program uses with dup2. Exits with 0 when no number was disturbed. */
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include "watchos-processes.h"

static volatile int stop, ticks;

static void tick(int s) {
  (void)s;
  ticks++;
}

static void* ask(void* arg) {
  (void)arg;

  while (!stop) {
    struct addrinfo* r = 0;

    if (getaddrinfo("localhost", "80", 0, &r) == 0) {
      freeaddrinfo(r);
    }
  }

  return 0;
}

static void* openFiles(void* arg) {
  (void)arg;

  while (!stop) {
    int fd = open("/dev/null", O_RDONLY);

    if (fd > 2) {
      close(fd);
    }
  }

  return 0;
}

/* Puts the descriptor HIGH on the numbers 3 to 6, which are free, unless OWN is 0. */
static int place(const char* what, int high, int rounds, int own) {
  struct stat a, b;
  int failed = 0, gone = 0, other = 0, written = 0, e = 0;
  fstat(high, &a);

  for (int i = 0; i < rounds; i++) {
    int n = 3 + i % 4;

    if (dup2(high, n) != n) {
      failed++;
      e = errno;
      continue;
    }

    if (own) {
      for (volatile int k = 0; k < 20000; k++) {
      }

      if (fstat(n, &b)) {
        gone++;
      } else if (b.st_ino != a.st_ino || b.st_dev != a.st_dev) {
        other++;
      } else if (b.st_size) {
        written++;
      }
    }

    close(n);
  }

  if (failed || gone || other || written)
    fprintf(stderr, "%s: dup2 failed %d (errno %d), gone %d, another file %d, written %d\n", what, failed, e, gone, other,
            written);
  return failed || gone || other || written;
}

int main(void) {
  /* TURNS: the threads run in turns, and a round can take a whole time slice. */
  const int rounds = getenv("TURNS") ? 20 : 2000;
  int result = 0;
  char name[] = "/tmp/thr-fds.XXXXXX";
  int f = mkstemp(name), high = fcntl(f, F_DUPFD, 100);
  struct itimerval on = {{0, 1000}, {0, 1000}}, off = {{0, 0}, {0, 0}};
  pthread_t t;
  close(f);
  unlink(name);

  signal(SIGVTALRM, tick);
  setitimer(ITIMER_VIRTUAL, &on, 0);
  result |= place("timer", high, rounds, 1);
  setitimer(ITIMER_VIRTUAL, &off, 0);

  pthread_create(&t, 0, ask, 0);
  result |= place("names", high, rounds, 1);
  stop = 1;
  pthread_join(t, 0);

  stop = 0;
  pthread_create(&t, 0, openFiles, 0);
  result |= place("open", high, rounds * 5, 0);
  stop = 1;
  pthread_join(t, 0);
  return result;
}
