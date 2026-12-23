/* kevent, fork and threads: a watch of a file in the parent survives a fork, a thread and a fork child that wait in
   kevent wake up, and threads that have ended leave no descriptors in the loader. The exit code is the number of the
   first check that fails. */
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/event.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

static int n;
#define CHECK(c)                                                                                                       \
  do {                                                                                                                 \
    n++;                                                                                                               \
    if (!(c)) {                                                                                                        \
      fprintf(stderr, "check %d: %s (line %d)\n", n, #c, __LINE__);                                                    \
      return n;                                                                                                        \
    }                                                                                                                  \
  } while (0)

static const struct timespec limit = {5, 0};
static int queue;

static void* waits(void* arg) {
  struct kevent e;

  (void)arg;
  return (void*)(long)(kevent(queue, NULL, 0, &e, 1, &limit) == 1 && e.filter == EVFILT_USER);
}

/* A thread waits in kevent, and this one triggers the event. */
static int wakesThread(void) {
  struct kevent e;
  pthread_t t;
  void* woken;

  queue = kqueue();
  EV_SET(&e, 1, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0, 0);
  CHECK(queue >= 0 && kevent(queue, &e, 1, NULL, 0, NULL) == 0);
  CHECK(pthread_create(&t, NULL, waits, NULL) == 0);
  usleep(2000);
  EV_SET(&e, 1, EVFILT_USER, 0, NOTE_TRIGGER, 0, 0);
  CHECK(kevent(queue, &e, 1, NULL, 0, NULL) == 0);
  CHECK(pthread_join(t, &woken) == 0 && woken);
  close(queue);
  return 0;
}

/* The number of descriptors of this process, as a child counts them: the process itself does not see those of the loader.
   0 without /proc. */
static int descriptors(void) {
  char path[64];
  int k = 0, status;

  snprintf(path, sizeof path, "/proc/%d/fd", getpid());
  pid_t p = fork();

  if (!p) {
    DIR* d = opendir(path);

    while (d && readdir(d) && k < 250)
      k++;
    _exit(k);
  }

  return waitpid(p, &status, 0) == p && WIFEXITED(status) ? WEXITSTATUS(status) : 0;
}

int main(void) {
  char name[] = "/tmp/kqueue-fork.XXXXXX";
  int file = mkstemp(name), q = kqueue(), status, r;
  struct kevent e;

  CHECK(file >= 0 && q >= 0);
  EV_SET(&e, file, EVFILT_VNODE, EV_ADD | EV_CLEAR, NOTE_WRITE | NOTE_EXTEND, 0, 0);
  CHECK(kevent(q, &e, 1, NULL, 0, NULL) == 0);
  CHECK(wakesThread() == 0);

  for (int i = 0; i < 2; i++) {
    pid_t p = fork();

    if (!p)
      _exit(wakesThread());
    CHECK(waitpid(p, &status, 0) == p && status == 0);
    CHECK(write(file, "x", 1) == 1);
    r = kevent(q, NULL, 0, &e, 1, &limit);
    CHECK(r == 1 && e.filter == EVFILT_VNODE && (e.fflags & NOTE_WRITE));
  }
  unlink(name);

  int before = descriptors();
  for (int i = 0; i < 50; i++)
    CHECK(wakesThread() == 0);
  CHECK(descriptors() <= before + 4);
  return 0;
}
