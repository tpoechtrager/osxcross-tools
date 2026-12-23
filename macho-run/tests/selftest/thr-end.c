/* A thread ends the program with exit, a signal or a fault while the first thread waits in a system call that only the
   end of the program ends, and the same in the child of a fork by another thread. The exit code is the number of the
   first check that fails. TURNS is set where the threads take turns on one CPU: F_SETLKW then stops all of them. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/event.h>
#include <sys/ipc.h>
#include <sys/sem.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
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

enum { Read, Poll, Kevent, Semop, Wait, Lock, Join, Pause, Waits };
enum { Exit, Signal, Fault, Ends };
static const char* const wait_names[] = {"read", "poll", "kevent", "semop", "wait4", "F_SETLKW", "join", "pause"};
static int end, pipe_fds[2], sem_id, lock_fd;

static double now(void) {
  struct timeval t;
  gettimeofday(&t, NULL);
  return (double)t.tv_sec + (double)t.tv_usec / 1e6;
}

static void* ender(void* arg) {
  usleep(20000);
  if (end == Exit)
    exit(3);
  if (end == Signal)
    kill(getpid(), SIGTERM);
  if (end == Fault)
    *(volatile int*)arg = 1;
  return NULL;
}

/* Waits until the program ends. */
static void block(int how, pthread_t other) {
  char c;
  struct pollfd p = {pipe_fds[0], POLLIN, 0};
  struct sembuf op = {0, -1, 0};
  struct flock l;
  struct kevent e;
  int q;
  switch (how) {
  case Read:
    read(pipe_fds[0], &c, 1);
    break;
  case Poll:
    poll(&p, 1, -1);
    break;
  case Kevent:
    q = kqueue();
    EV_SET(&e, pipe_fds[0], EVFILT_READ, EV_ADD, 0, 0, 0);
    kevent(q, &e, 1, &e, 1, NULL);
    break;
  case Semop:
    semop(sem_id, &op, 1);
    break;
  case Wait:
    q = fork();
    if (!q) {
      close(pipe_fds[1]);
      read(pipe_fds[0], &c, 1); /* until the first process closes the pipe */
      _exit(0);
    }
    waitpid(q, NULL, 0);
    break;
  case Lock:
    memset(&l, 0, sizeof(l));
    l.l_type = F_WRLCK;
    fcntl(lock_fd, F_SETLKW, &l);
    break;
  case Join:
    pthread_join(other, NULL);
    break;
  case Pause:
    pause();
    break;
  }
  fprintf(stderr, "%s returned\n", wait_names[how]);
  _exit(99);
}

/* The program that is to end: the first thread waits, another one ends it. */
static void* program(void* how) {
  pthread_t t;
  if (pthread_create(&t, NULL, ender, NULL))
    _exit(98);
  block((int)(long)how, t);
  return NULL;
}

/* fork in a thread that is not the first: the end of the child is the one of PROGRAM. */
static void* forks(void* how) {
  int s;
  pid_t p = fork();
  if (!p)
    program(how);
  if (p < 0 || waitpid(p, &s, 0) != p)
    _exit(97);
  if (WIFSIGNALED(s)) {
    signal(WTERMSIG(s), SIG_DFL);
    raise(WTERMSIG(s));
  }
  _exit(WEXITSTATUS(s));
}

/* The child is a program of its own: its status, or -1 when it does not end in time. */
static int run(int how, int nested) {
  double start = now();
  int s;
  pid_t p = fork();
  if (!p) {
    pthread_t t;
    if (!nested)
      program((void*)(long)how);
    pthread_create(&t, NULL, forks, (void*)(long)how);
    pthread_join(t, NULL);
    _exit(96);
  }
  while (now() - start < 5) {
    if (waitpid(p, &s, WNOHANG) == p)
      return s;
    usleep(5000);
  }
  kill(p, SIGKILL);
  waitpid(p, &s, 0);
  return -1;
}

int main(void) {
  char name[] = "/tmp/thr-end.XXXXXX";
  struct flock l;
  int how, nested;
  CHECK(pipe(pipe_fds) == 0);
  sem_id = semget(IPC_PRIVATE, 1, IPC_CREAT | 0600);
  CHECK(sem_id != -1 || errno == ENOSYS);
  lock_fd = mkstemp(name);
  CHECK(lock_fd != -1 && unlink(name) == 0);
  memset(&l, 0, sizeof(l));
  l.l_type = F_WRLCK;
  CHECK(fcntl(lock_fd, F_SETLK, &l) == 0); /* the children do not inherit it */
  for (nested = 0; nested < 2; nested++) {
    for (how = 0; how < Waits; how++) {
      if ((how == Semop && sem_id == -1) || (how == Lock && getenv("TURNS")))
        continue;
      for (end = 0; end < Ends; end++) {
        int s = run(how, nested);
        int ok = end == Exit     ? WIFEXITED(s) && WEXITSTATUS(s) == 3
                 : end == Signal ? WIFSIGNALED(s) && WTERMSIG(s) == SIGTERM
                                 : WIFSIGNALED(s) && (WTERMSIG(s) == SIGSEGV || WTERMSIG(s) == SIGBUS);
        if (s == -1 || !ok)
          fprintf(stderr, "%s, end %d, nested %d: status %#x\n", wait_names[how], end, nested, s);
        CHECK(s != -1 && ok);
      }
    }
  }
  if (sem_id != -1)
    semctl(sem_id, 0, IPC_RMID);
  return 0;
}
