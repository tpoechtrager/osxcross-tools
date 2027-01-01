// The descriptors of the loader are closed descriptors for the program, and a low descriptor limit of the program
// does not break the loader. The exit code is the number of the first check that fails.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <sys/event.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#if __has_include(<libproc.h>)
#include <libproc.h>
#endif
#include "watchos-processes.h"

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

extern char** environ;

static void* nothing(void* a) { return a; }
static volatile sig_atomic_t got;
static void handler(int s) { got = s; }

static int isOpen(int fd) { return fcntl(fd, F_GETFD) >= 0; }

// -1, or a descriptor number that shows up although it is not open
static int ghost(int from, int to) {
  for (int fd = from; fd < to; fd++) {
    char path[32];
    struct stat st;
    snprintf(path, sizeof path, "/dev/fd/%d", fd);
    if (!isOpen(fd) && (stat(path, &st) == 0 || access(path, F_OK) == 0 || open(path, O_RDONLY) >= 0))
      return fd;
  }
  return -1;
}

static int listed(void) {
  DIR* d = opendir("/dev/fd");
  if (!d)
    return 1;
  for (struct dirent* e; (e = readdir(d));) {
    if (e->d_name[0] != '.' && !isOpen(atoi(e->d_name)))
      return 1;
  }
  return closedir(d);
}

static int threadsAndSignals(void) {
  pthread_t t;
  if (pthread_create(&t, NULL, nothing, NULL) || pthread_join(t, NULL))
    return 1;
  got = 0;
  signal(SIGUSR1, handler);
  return raise(SIGUSR1) || got != SIGUSR1;
}

int main(int argc, char** argv) {
  struct rlimit rl;

  if (argc > 1 && !strcmp(argv[1], "low")) { // started with the low limit; the test table passes "arg1"
    return threadsAndSignals() || listed() ? 1 : 0;
  }

  close(6);
  CHECK(getrlimit(RLIMIT_NOFILE, &rl) == 0 && rl.rlim_cur <= rl.rlim_max);
  CHECK(getdtablesize() == (int)rl.rlim_cur);
  CHECK(ghost(3, 1100) < 0);
  // the hard limit of macOS can be RLIM_INFINITY, which is no descriptor number
  int top = rl.rlim_max < 0x100000 ? (int)rl.rlim_max : 0x100000;
  struct stat st;
  CHECK(stat("/dev/fd/6", &st) < 0 && errno == EBADF);
  CHECK(open("/dev/fd/6", O_RDONLY) < 0 && errno == EBADF);
  CHECK(access("/dev/fd/6", F_OK) < 0 && errno == EBADF);
  CHECK(ghost(top - 8, top) < 0);
  CHECK(threadsAndSignals() == 0);
  int q = kqueue();
  CHECK(q >= 0 && listed() == 0);
  CHECK(ghost(top, top + 64) < 0);
  for (int fd = top; fd < top + 64; fd++) {
    CHECK(fcntl(fd, F_GETFD) < 0 && errno == EBADF);
    CHECK(close(fd) < 0 && errno == EBADF);
    CHECK(dup(fd) < 0 && errno == EBADF);
    CHECK(dup2(0, fd) < 0 && errno == EBADF);
    CHECK(fchmod(fd, 0600) < 0 && errno == EBADF);
    CHECK(fchown(fd, (uid_t)-1, (gid_t)-1) < 0 && errno == EBADF);
    CHECK(futimes(fd, NULL) < 0 && errno == EBADF);
  }
  close(q);
#if __has_include(<libproc.h>)
  struct proc_fdinfo fds[256];
  int bytes = proc_pidinfo(getpid(), PROC_PIDLISTFDS, 0, fds, sizeof fds);
  CHECK(bytes > 0);
  for (int i = 0; i < bytes / (int)sizeof fds[0]; i++)
    CHECK(isOpen(fds[i].proc_fd));
#endif

  // ulimit -n 6
  for (int fd = 3; fd < 64; fd++)
    close(fd);
  struct rlimit low = {6, rl.rlim_max};
  CHECK(setrlimit(RLIMIT_NOFILE, &low) == 0);
  CHECK(getdtablesize() == 6);
  CHECK(open("/dev/null", O_RDONLY) == 3 && open("/dev/null", O_RDONLY) == 4 && open("/dev/null", O_RDONLY) == 5);
  CHECK(open("/dev/null", O_RDONLY) < 0 && errno == EMFILE);
  CHECK(dup2(0, 6) < 0 && errno == EBADF);
  CHECK(threadsAndSignals() == 0);
  close(5);
  CHECK(listed() == 0);
  pid_t pid;
  int status;
  char* child[] = {argv[0], "low", NULL};
  CHECK(posix_spawn(&pid, argv[0], NULL, NULL, child, environ) == 0);
  CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
  return 0;
}
