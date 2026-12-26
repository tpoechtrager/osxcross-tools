/* sigwait, pause and sigsuspend of the only thread, without a handler or timer: they wait for a signal of another
   process. With several threads, too. MODE=none: a sigwait that no signal can end is a deadlock with green threads. */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(x) \
  do { \
    if (!(x)) { \
      printf("sigwait-outside: line %d failed, errno %d\n", __LINE__, errno); \
      exit(1); \
    } \
  } while (0)

/* A child waits and sends SIGUSR1 to this process, whose sigwait takes it. */
static void from_child(void) {
  sigset_t set;
  int sig = 0, status;
  sigemptyset(&set);
  sigaddset(&set, SIGUSR1);
  CHECK(sigprocmask(SIG_BLOCK, &set, 0) == 0);
  pid_t pid = fork();
  CHECK(pid >= 0);
  if (!pid) {
    usleep(300000);
    _exit(kill(getppid(), SIGUSR1) != 0);
  }
  CHECK(sigwait(&set, &sig) == 0 && sig == SIGUSR1);
  CHECK(waitpid(pid, &status, 0) == pid && status == 0);
}

/* The default action of SIGTERM ends a child that waits in pause or sigsuspend. */
static void ended(int suspend) {
  int status, p[2];
  CHECK(pipe(p) == 0);
  pid_t pid = fork();
  CHECK(pid >= 0);
  if (!pid) {
    sigset_t none;
    sigemptyset(&none);
    CHECK(write(p[1], "x", 1) == 1);
    if (suspend)
      sigsuspend(&none);
    else
      pause();
    _exit(9);
  }
  char c;
  CHECK(read(p[0], &c, 1) == 1);
  usleep(300000);
  CHECK(kill(pid, SIGTERM) == 0);
  CHECK(waitpid(pid, &status, 0) == pid);
  CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM);
  close(p[0]);
  close(p[1]);
}

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static void* blocked(void* arg) {
  pthread_mutex_lock(&lock);
  pthread_mutex_unlock(&lock);
  return arg;
}

int main(void) {
  const char* mode = getenv("MODE");
  if (mode && !strcmp(mode, "none")) {
    sigset_t set;
    int sig;
    sigemptyset(&set);
    puts("ok"); /* the expected output of this file */
    fflush(stdout);
    sigwait(&set, &sig);
    return 1;
  }
  from_child();
  ended(0);
  ended(1);
  pthread_t th;
  pthread_mutex_lock(&lock);
  CHECK(pthread_create(&th, 0, blocked, 0) == 0);
  from_child();
  pthread_mutex_unlock(&lock);
  CHECK(pthread_join(th, 0) == 0);
  puts("ok");
  return 0;
}
