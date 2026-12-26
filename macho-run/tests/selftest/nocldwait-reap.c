/* With SIGCHLD ignored or SA_NOCLDWAIT, children are gone as soon as they end, without a wait of the program. After the
   setting changes back, the new children can be waited for. */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

#define CHECK(x) \
  do { \
    if (!(x)) { \
      printf("nocldwait-reap: line %d failed, errno %d\n", __LINE__, errno); \
      exit(1); \
    } \
  } while (0)

#define COUNT 50

static void unused(int sig) {
  (void)sig;
}

static pid_t run(const char* command) {
  pid_t pid;
  char* argv[] = {"sh", "-c", (char*)command, 0};
  CHECK(posix_spawn(&pid, "/bin/sh", 0, 0, argv, environ) == 0);
  return pid;
}

/* No process, not even a zombie. */
static void gone(pid_t pid) {
  for (int i = 0; kill(pid, 0) == 0; i++) {
    CHECK(i < 3000);
    usleep(10000);
  }
  CHECK(errno == ESRCH);
}

static void setting(void (*handler)(int), int flags) {
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = handler;
  sa.sa_flags = flags;
  CHECK(sigaction(SIGCHLD, &sa, 0) == 0);
}

static void ignored(void (*handler)(int), int flags) {
  pid_t pids[COUNT];
  int status;
  setting(handler, flags);
  for (int i = 0; i < COUNT; i++)
    pids[i] = run("exit 0");
  for (int i = 0; i < COUNT; i++)
    gone(pids[i]);
  /* A wait lasts until the last child has ended. */
  pid_t pid = run("sleep 0.2");
  CHECK(waitpid(-1, &status, 0) == -1 && errno == ECHILD);
  gone(pid);

  setting(SIG_DFL, 0);
  CHECK(waitpid(-1, &status, WNOHANG) == -1 && errno == ECHILD);
  pid = run("exit 3");
  CHECK(waitpid(-1, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 3);
  pid = run("exit 4");
  usleep(100000);
  CHECK(waitpid(pid, &status, 0) == pid && WEXITSTATUS(status) == 4);
  CHECK(waitpid(0, &status, WNOHANG) == -1 && errno == ECHILD);
}

static int result;

static void* waiter(void* arg) {
  int status;
  result = waitpid(-1, &status, 0) == -1 ? errno : 0;
  return arg;
}

int main(void) {
  ignored(SIG_IGN, 0);
  ignored(SIG_DFL, SA_NOCLDWAIT);
  ignored(unused, SA_NOCLDWAIT);

  /* The setting changes while a thread waits. */
  pthread_t th;
  pid_t pid = run("sleep 0.5");
  CHECK(pthread_create(&th, 0, waiter, 0) == 0);
  usleep(100000);
  setting(SIG_IGN, 0);
  CHECK(pthread_join(th, 0) == 0);
  CHECK(result == ECHILD);
  gone(pid);
  puts("ok");
  return 0;
}
