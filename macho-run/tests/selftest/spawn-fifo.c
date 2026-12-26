/* posix_spawn whose file actions wait for the other end of a FIFO: the other threads go on. The child gets the
   descriptors from the time of the call, also when a thread closes them and reuses their numbers meanwhile. The same
   with POSIX_SPAWN_SETEXEC. Real threads only: green threads wait in the call. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(x) \
  do { \
    if (!(x)) { \
      printf("spawn-fifo: line %d failed, errno %d\n", __LINE__, errno); \
      exit(1); \
    } \
  } while (0)

extern char** environ;

static char fifo[64], file[64], other[64];
static int kept = 40, closed = 41;
static pid_t reaped;
static pthread_t reaping;
static int reap;

static void put(const char* path, const char* text) {
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  CHECK(fd >= 0 && write(fd, text, strlen(text)) == (ssize_t)strlen(text));
  close(fd);
}

/* A thread that waits for any child while the call that starts it has not returned. */
static void* reaper(void* arg) {
  int status;
  reaped = waitpid(-1, &status, 0);
  CHECK(reaped > 0 && status == 0);
  return arg;
}

/* Reuses the number of the inherited descriptor, starts processes, and only then writes to the FIFO. */
static void* writer(void* arg) {
  usleep(200000);
  int fd = open(other, O_RDONLY);
  CHECK(fd >= 0 && dup2(fd, kept) == kept);
  close(fd);

  pid_t pid;
  int status;
  CHECK(posix_spawn(&pid, "/bin/sh", 0, 0, (char*[]){"sh", "-c", "exit 0", 0}, environ) == 0);
  CHECK(waitpid(pid, &status, 0) == pid && status == 0);
  pid = fork();
  CHECK(pid >= 0);
  if (!pid)
    _exit(5);
  CHECK(waitpid(pid, &status, 0) == pid && WEXITSTATUS(status) == 5);

  if (reap) {
    CHECK(pthread_create(&reaping, 0, reaper, 0) == 0);
    usleep(100000);
  }

  int w = open(fifo, O_WRONLY);
  CHECK(w >= 0 && write(w, "fifo ", 5) == 5);
  close(w);
  return arg;
}

static void run(short flags, const char* script, int with_reaper) {
  int out[2], status;
  char buf[64] = "";
  size_t len = 0;
  ssize_t n;
  posix_spawn_file_actions_t fa;
  posix_spawnattr_t attr;
  pthread_t th;
  pid_t pid;

  put(file, "kept ");
  put(other, "other ");
  int fd = open(file, O_RDONLY);
  CHECK(fd >= 0 && dup2(fd, kept) == kept && dup2(fd, closed) == closed && fcntl(closed, F_SETFD, FD_CLOEXEC) == 0);
  close(fd);
  CHECK(pipe(out) == 0);
  CHECK(posix_spawn_file_actions_init(&fa) == 0 && posix_spawnattr_init(&attr) == 0);
  CHECK(posix_spawn_file_actions_addopen(&fa, 0, fifo, O_RDONLY, 0) == 0);
  CHECK(posix_spawn_file_actions_adddup2(&fa, out[1], 1) == 0);
  CHECK(posix_spawn_file_actions_adddup2(&fa, 2, 2) == 0);
  if (flags)
    CHECK(posix_spawn_file_actions_adddup2(&fa, kept, kept) == 0);
  CHECK(posix_spawnattr_setflags(&attr, flags) == 0);
  reap = with_reaper;
  CHECK(pthread_create(&th, 0, writer, 0) == 0);
  char* argv[] = {"sh", "-c", (char*)script, 0};
  CHECK(posix_spawn(&pid, "/bin/sh", &fa, &attr, argv, environ) == 0);
  CHECK(pthread_join(th, 0) == 0);
  close(out[1]);
  while ((n = read(out[0], buf + len, sizeof buf - 1 - len)) > 0)
    len += (size_t)n;
  if (strcmp(buf, "fifo kept ") != 0) {
    printf("spawn-fifo: output \"%s\"\n", buf);
    exit(1);
  }
  if (reap) {
    CHECK(pthread_join(reaping, 0) == 0);
    CHECK(reaped == pid);
  } else {
    CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
  }
  CHECK(waitpid(-1, &status, WNOHANG) == -1 && errno == ECHILD);
  close(out[0]);
  close(kept);
  close(closed);
  posix_spawn_file_actions_destroy(&fa);
  posix_spawnattr_destroy(&attr);
}

static void* other_end(void* arg) {
  usleep(200000);
  CHECK(open(fifo, O_WRONLY) >= 0);
  return arg;
}

static void* aborter(void* arg) {
  usleep(200000);
  abort();
  return arg;
}

/* abort() while the call waits ends the process. */
static void aborts(void) {
  int status;
  pid_t pid = fork();
  CHECK(pid >= 0);
  if (!pid) {
    posix_spawn_file_actions_t fa;
    pthread_t th;
    pid_t child;
    CHECK(posix_spawn_file_actions_init(&fa) == 0);
    CHECK(posix_spawn_file_actions_addopen(&fa, 0, fifo, O_RDONLY, 0) == 0);
    CHECK(pthread_create(&th, 0, aborter, 0) == 0);
    posix_spawn(&child, "/bin/sh", &fa, 0, (char*[]){"sh", "-c", "exit 0", 0}, environ);
    _exit(9);
  }
  CHECK(waitpid(pid, &status, 0) == pid && WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT);
  int w = open(fifo, O_WRONLY); /* lets the child that was left behind go on */
  CHECK(w >= 0);
  close(w);
}

/* The process replaces itself: the script ends the test. */
static void replace(void) {
  posix_spawn_file_actions_t fa;
  posix_spawnattr_t attr;
  pthread_t th;
  pid_t pid;
  char script[128];
  CHECK(posix_spawn_file_actions_init(&fa) == 0 && posix_spawnattr_init(&attr) == 0);
  CHECK(posix_spawn_file_actions_addopen(&fa, 0, fifo, O_RDONLY, 0) == 0);
  CHECK(posix_spawn_file_actions_adddup2(&fa, 1, 1) == 0);
  CHECK(posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETEXEC) == 0);
  CHECK(pthread_create(&th, 0, other_end, 0) == 0);
  snprintf(script, sizeof script, "rm %s; echo ok", fifo);
  char* argv[] = {"sh", "-c", script, 0};
  posix_spawn(&pid, "/bin/sh", &fa, &attr, argv, environ);
  CHECK(0);
}

int main(void) {
  snprintf(fifo, sizeof fifo, "/tmp/spawn-fifo.%d", (int)getpid());
  snprintf(file, sizeof file, "%s.kept", fifo);
  snprintf(other, sizeof other, "%s.other", fifo);
  CHECK(mkfifo(fifo, 0600) == 0);
  /* The script fails if the descriptor with FD_CLOEXEC reached it. */
  const char* script = "if ( : <&41 ) 2>/dev/null; then exit 9; fi; cat; cat <&40";
  run(0, script, 0);
  run(0, script, 1);
  run(POSIX_SPAWN_CLOEXEC_DEFAULT, script, 0);
  unlink(file);
  unlink(other);
  aborts();
  replace();
  return 1;
}
