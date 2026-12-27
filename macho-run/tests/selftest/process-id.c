// getpid in the children of fork, vfork and posix_spawn, and in threads that call it while a child of vfork uses the
// same memory.
#include <pthread.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(cond)                                                    \
  do {                                                                 \
    if (!(cond)) {                                                     \
      fprintf(stderr, "process-id: line %d: %s\n", __LINE__, #cond);   \
      _exit(1);                                                        \
    }                                                                  \
  } while (0)

extern char** environ;

static pid_t own;
static int end;

static void* ask(void* a) {
  while (!__atomic_load_n(&end, __ATOMIC_SEQ_CST)) {
    for (int i = 0; i < 100; i++)
      CHECK(getpid() == own);
    usleep(100);
  }
  return a;
}

static void reap(pid_t pid) {
  int st;

  CHECK(pid > 0 && waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);
}

// The child writes its getpid to the pipe.
static void tells(const int p[2], pid_t pid) {
  pid_t told;

  CHECK(read(p[0], &told, sizeof told) == sizeof told && told == pid);
  reap(pid);
}

static void children(char* self, int p[2]) {
  char fd[16];
  char* args[] = {self, "start", fd, NULL};
  pid_t pid;

  snprintf(fd, sizeof fd, "%d", p[1]);
  if ((pid = fork()) == 0) {
    pid_t me = getpid();

    CHECK(me != own && getppid() == own && write(p[1], &me, sizeof me) == sizeof me);
    own = me;
    if ((pid = fork()) == 0)
      _exit(!(getpid() != own && getppid() == own));
    reap(pid);
    if ((pid = vfork()) == 0)
      _exit(!(getpid() != own && getppid() == own));
    reap(pid);
    CHECK(getpid() == own);
    _exit(0);
  }
  tells(p, pid);

  if ((pid = vfork()) == 0) {
    pid_t me = getpid();

    usleep(2000); // the other threads of the parent go on
    _exit(!(me != own && getpid() == me && getppid() == own && write(p[1], &me, sizeof me) == sizeof me));
  }
  CHECK(getpid() == own);
  tells(p, pid);

  if ((pid = vfork()) == 0) {
    execve(self, args, environ);
    _exit(127);
  }
  tells(p, pid);

  CHECK(posix_spawn(&pid, self, NULL, NULL, args, environ) == 0);
  tells(p, pid);
  CHECK(getpid() == own);
}

static void* from_thread(void* a) {
  int p[2];

  CHECK(pipe(p) == 0);
  for (int i = 0; i < 5; i++)
    children(a, p);
  close(p[0]);
  close(p[1]);
  return NULL;
}

int main(int argc, char** argv) {
  pthread_t t, asking[2];

  own = getpid();
  if (argc == 3) {
    // Once more in the same process.
    char* args[] = {argv[0], "start", argv[2], "again", NULL};
    execve(argv[0], args, environ);
    _exit(1);
  }
  if (argc == 4)
    return write(atoi(argv[2]), &own, sizeof own) != sizeof own;

  from_thread(argv[0]);
  for (int i = 0; i < 2; i++)
    CHECK(pthread_create(&asking[i], NULL, ask, NULL) == 0);
  CHECK(pthread_create(&t, NULL, from_thread, argv[0]) == 0 && pthread_join(t, NULL) == 0);
  __atomic_store_n(&end, 1, __ATOMIC_SEQ_CST);
  for (int i = 0; i < 2; i++)
    CHECK(pthread_join(asking[i], NULL) == 0);
  puts("process-id: ok");
  return 0;
}
