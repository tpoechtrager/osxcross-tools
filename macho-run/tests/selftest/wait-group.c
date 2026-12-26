/* waitpid(0), waitpid(-pgid), wait4 and waitid for a process group: only the children of the program count. ECHILD
   when none is in the group, also when the last one leaves it or is taken by another thread during the call. */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(x) \
  do { \
    if (!(x)) { \
      printf("wait-group: line %d failed, errno %d\n", __LINE__, errno); \
      exit(1); \
    } \
  } while (0)

#define NONE(x) \
  do { \
    errno = 0; \
    CHECK((x) == -1 && errno == ECHILD); \
  } while (0)

/* A child that waits for a byte of *fd and then exits with 7. OWN: in a process group of its own. */
static pid_t child(int* fd, int own) {
  int p[2], ready[2];
  char c;
  CHECK(pipe(p) == 0 && pipe(ready) == 0);
  pid_t pid = fork();
  CHECK(pid >= 0);
  if (!pid) {
    close(p[1]);
    if (own)
      setpgid(0, 0);
    write(ready[1], "x", 1);
    read(p[0], &c, 1);
    _exit(7);
  }
  CHECK(read(ready[0], &c, 1) == 1);
  close(ready[0]);
  close(ready[1]);
  close(p[0]);
  *fd = p[1];
  return pid;
}

static void finish(pid_t pid, int fd) {
  int status = 0;
  close(fd);
  CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 7);
}

static void* release(void* arg) {
  usleep(200000);
  close(*(int*)arg);
  return 0;
}

static void* move(void* arg) {
  usleep(200000);
  CHECK(setpgid(*(pid_t*)arg, 0) == 0);
  return 0;
}

static int results[2];

static void* waiter(void* arg) {
  int status;
  pid_t r = waitpid(0, &status, 0);
  results[(int)(long)arg] = r > 0 ? r : -errno;
  return 0;
}

int main(void) {
  int fd, status;
  struct rusage ru;
  siginfo_t info;
  pthread_t th, th2;

  pid_t pid = child(&fd, 1);
  NONE(waitpid(0, &status, WNOHANG));
  NONE(waitpid(0, &status, 0));
  NONE(waitpid(0, &status, WUNTRACED | WCONTINUED));
  NONE(waitpid(-getpgrp(), &status, 0));
  NONE(wait4(0, &status, 0, &ru));
  NONE(waitid(P_PGID, (id_t)getpgrp(), &info, WEXITED));
  NONE(waitid(P_PGID, (id_t)getpgrp(), &info, WEXITED | WNOWAIT));
  CHECK(waitpid(-pid, &status, WNOHANG) == 0);
  CHECK(waitpid(-1, &status, WNOHANG | WUNTRACED) == 0);
  finish(pid, fd);

  /* A child of the own group. */
  pid = child(&fd, 0);
  CHECK(waitpid(0, &status, WNOHANG) == 0);
  CHECK(wait3(&status, WNOHANG, &ru) == 0);
  CHECK(pthread_create(&th, 0, release, &fd) == 0);
  CHECK(waitpid(0, &status, 0) == pid && WEXITSTATUS(status) == 7);
  CHECK(pthread_join(th, 0) == 0);
  NONE(waitpid(0, &status, 0));

  /* It leaves the group while the call waits, another child stays outside. */
  int other;
  pid_t out = child(&other, 1);
  pid = child(&fd, 0);
  CHECK(pthread_create(&th, 0, move, &pid) == 0);
  NONE(waitpid(0, &status, 0));
  CHECK(pthread_join(th, 0) == 0);
  finish(pid, fd);

  /* Two threads wait for one child of the group: one gets it. */
  pid = child(&fd, 0);
  CHECK(pthread_create(&th, 0, waiter, (void*)0) == 0 && pthread_create(&th2, 0, waiter, (void*)1) == 0);
  usleep(200000);
  close(fd);
  CHECK(pthread_join(th, 0) == 0 && pthread_join(th2, 0) == 0);
  CHECK((results[0] == pid && results[1] == -ECHILD) || (results[1] == pid && results[0] == -ECHILD));
  finish(out, other);
  NONE(waitpid(-1, &status, WNOHANG));
  puts("ok");
  return 0;
}
