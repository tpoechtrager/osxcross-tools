// Results and errno values of process, pipe, poll, select and signal calls: wait with and without children, stop and
// continue, exit statuses, spawn errors and file actions, poll and select on pipes, sigaction, sigaltstack,
// nanosleep, uname and others. The expected values were measured on macOS 26. The exit code is the number
// of the first failed check.
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char** environ;
static int n, failed;
// V: the value of the call, -1 stays, other results are 0 (pids and descriptors differ); X: the exact value.
#define V(x) ((long)(x) < 0 ? -1L : 0L)
#define T(call, ret, err) check(__LINE__, V(call), (ret), errno, (err))
#define X(call, ret, err) check(__LINE__, (long)(call), (ret), errno, (err))
static void check(int line, long got, long ret, int e, int err) {
  n++;
  if (getenv("PROBE")) {
    printf("%d %ld %d\n", n, got, got == -1 ? e : 0);
    errno = 0;
    return;
  }
  if (got != ret || (got == -1 && e != err)) {
    fprintf(stderr, "check %d failed, line %d: result %ld (want %ld), errno %d (want %d)\n", n, line, got, ret, e, err);
    if (!failed)
      failed = n;
  }
  errno = 0;
}

static pid_t sh(const char* script) {
  pid_t pid;
  char* args[] = {"sh", "-c", (char*)script, 0};

  return posix_spawn(&pid, "/bin/sh", 0, 0, args, environ) == 0 ? pid : -1;
}

static void count(int sig) {}

static int status_of(const char* script) {
  int st = -1;
  pid_t pid = sh(script);
  if (waitpid(pid, &st, 0) != pid)
    return -1;
  return st;
}

int main(void) {
  int st, p[2];
  char buf[64];
  pid_t pid;
  errno = 0;

  // wait without children
  T(wait(&st), -1, 10);
  T(waitpid(-1, &st, WNOHANG), -1, 10);
  T(waitpid(99999, &st, 0), -1, 10);
  T(waitpid(0, &st, 0), -1, 10);
  T(waitpid(-1, &st, 0x40000000), -1, EINVAL);
  T(kill(99999, 0), -1, 3);
  T(kill(99999, SIGTERM), -1, 3);
  T(kill(getpid(), 0), 0, 0);
  T(kill(getpid(), 99), -1, EINVAL);
  T(kill(getpid(), -1), -1, EINVAL);

  // exit statuses
  X(status_of("exit 0"), 0, 0);
  X(status_of("exit 7"), 1792, 0);
  X(status_of("exit 255"), 65280, 0);
  X(status_of("exit 300"), 11264, 0);
  X(status_of("kill -TERM $$"), 15, 0);
  X(status_of("kill -KILL $$"), 9, 0);
  X(status_of("kill -USR1 $$"), 30, 0);
  X(status_of("kill -HUP $$"), 1, 0);
  X(status_of("kill -PIPE $$"), 13, 0);
  X(status_of("kill -ABRT $$") & 0x7f, 6, 0);

  // a running child: WNOHANG, stop, continue, terminate
  pid = sh("sleep 20");
  T(pid, 0, 0);
  X(waitpid(pid, &st, WNOHANG), 0, 0);
  T(kill(pid, SIGSTOP), 0, 0);
  X(waitpid(pid, &st, WUNTRACED) == pid && WIFSTOPPED(st) && WSTOPSIG(st) == SIGSTOP, 1, 0);
  X(st, 4479, 0);
  X(waitpid(pid, &st, WNOHANG | WUNTRACED), 0, 0);
  T(kill(pid, SIGCONT), 0, 0);
  X(waitpid(pid, &st, WCONTINUED) == pid && WIFCONTINUED(st), 1, 0);
  T(kill(pid, SIGTERM), 0, 0);
  X(waitpid(pid, &st, 0) == pid && WIFSIGNALED(st) && WTERMSIG(st) == SIGTERM, 1, 0);
  T(waitpid(pid, &st, 0), -1, 10);
  T(kill(pid, 0), -1, 3);

  // wait4 and rusage
  struct rusage ru;
  pid = sh("exit 3");
  X(wait4(pid, &st, 0, &ru) == pid && WEXITSTATUS(st) == 3, 1, 0);
  X(ru.ru_utime.tv_sec >= 0 && ru.ru_maxrss > 0, 1, 0);
  T(getrusage(99, &ru), -1, EINVAL);
  T(getrusage(RUSAGE_SELF, &ru), 0, 0);
  T(getrusage(RUSAGE_CHILDREN, &ru), 0, 0);

  // posix_spawn errors and file actions
  posix_spawn_file_actions_t fa;
  X(posix_spawn(&pid, "/no/such/program", 0, 0, (char*[]){"x", 0}, environ), 2, 0);
  X(posix_spawn(&pid, "/tmp", 0, 0, (char*[]){"x", 0}, environ), 13, 0);
  X(posix_spawn(&pid, "/etc/passwd", 0, 0, (char*[]){"x", 0}, environ), 13, 0);
  X(posix_spawn(&pid, "", 0, 0, (char*[]){"x", 0}, environ), 2, 0);
  X(posix_spawnp(&pid, "no-such-program-xyz", 0, 0, (char*[]){"x", 0}, environ), 2, 0);
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_adddup2(&fa, 999, 1);
  X(posix_spawn(&pid, "/bin/sh", &fa, 0, (char*[]){"sh", "-c", "exit 0", 0}, environ), 9, 0);
  posix_spawn_file_actions_destroy(&fa);
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_addopen(&fa, 5, "/no/such/file", O_RDONLY, 0);
  X(posix_spawn(&pid, "/bin/sh", &fa, 0, (char*[]){"sh", "-c", "exit 0", 0}, environ), 2, 0);
  posix_spawn_file_actions_destroy(&fa);
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_addclose(&fa, 999);
  X(posix_spawn(&pid, "/bin/sh", &fa, 0, (char*[]){"sh", "-c", "exit 0", 0}, environ), 9, 0);
  posix_spawn_file_actions_destroy(&fa);
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_addopen(&fa, 7, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_addclose(&fa, 7);
  X(posix_spawn(&pid, "/bin/sh", &fa, 0, (char*[]){"sh", "-c", "exec 7<&- 2>/dev/null; exit 0", 0}, environ), 0, 0);
  X(waitpid(pid, &st, 0) == pid && WEXITSTATUS(st) == 0, 1, 0);
  posix_spawn_file_actions_destroy(&fa);
  // a descriptor that is open in the parent is inherited by default, one with FD_CLOEXEC is not (macOS)
  T(pipe(p), 0, 0);
  fcntl(p[1], F_SETFD, FD_CLOEXEC);
  snprintf(buf, sizeof buf, "test -e /dev/fd/%d", p[0]);
  X((status_of(buf) >> 8), 0, 0);
  snprintf(buf, sizeof buf, "test -e /dev/fd/%d", p[1]);
  X((status_of(buf) >> 8), 1, 0);
  close(p[0]);
  close(p[1]);

  // pipes, poll and select
  T(pipe(p), 0, 0);
  struct pollfd pf[2] = {{p[0], POLLIN, 0}, {p[1], POLLOUT, 0}};
  X(poll(pf, 2, 0), 1, 0);
  X(pf[0].revents, 0, 0);
  X(pf[1].revents, 4, 0);
  write(p[1], "abc", 3);
  X(poll(pf, 2, 0), 2, 0);
  X(pf[0].revents, 1, 0);
  read(p[0], buf, 3);
  close(p[1]);
  pf[0].events = POLLIN;
  X(poll(pf, 1, 0), 1, 0);
  X(pf[0].revents & POLLHUP, 16, 0);
  X(read(p[0], buf, 3), 0, 0);
  close(p[0]);
  pf[0].fd = 999;
  X(poll(pf, 1, 0), 1, 0);
  X(pf[0].revents, 32, 0);
  pf[0].fd = -1;
  X(poll(pf, 1, 0), 0, 0);
  T(poll(pf, (nfds_t)-1, 0), -1, EINVAL);
  X(poll(0, 0, 10), 0, 0);
  T(pipe(p), 0, 0);
  fd_set rs, ws;
  FD_ZERO(&rs);
  FD_ZERO(&ws);
  FD_SET(p[0], &rs);
  FD_SET(p[1], &ws);
  struct timeval tv = {0, 0};
  X(select(p[1] + 1, &rs, &ws, 0, &tv), 1, 0);
  X(FD_ISSET(p[1], &ws) != 0 && !FD_ISSET(p[0], &rs), 1, 0);
  FD_ZERO(&rs);
  FD_SET(p[0], &rs);
  tv.tv_usec = 20000;
  X(select(p[0] + 1, &rs, 0, 0, &tv), 0, 0);
  tv.tv_sec = -1;
  T(select(p[0] + 1, &rs, 0, 0, &tv), -1, EINVAL);
  tv.tv_sec = 0;
  T(select(-1, 0, 0, 0, &tv), -1, EINVAL);
  X(select(0, 0, 0, 0, &tv), 0, 0);
  // a non-blocking pipe: EAGAIN when empty, and when full
  fcntl(p[0], F_SETFL, O_NONBLOCK);
  fcntl(p[1], F_SETFL, O_NONBLOCK);
  T(read(p[0], buf, 1), -1, 35);
  long total = 0;
  char chunk[1024];
  memset(chunk, 'x', sizeof chunk);
  ssize_t w;
  while ((w = write(p[1], chunk, sizeof chunk)) > 0)
    total += w;
  T(w, -1, 35);
  X(total >= 4096 && total <= 1048576, 1, 0);
  close(p[0]);
  close(p[1]);

  // fcntl on descriptors, dup flags
  T(pipe(p), 0, 0);
  X(fcntl(p[0], F_GETFD), 0, 0);
  X(fcntl(p[0], F_SETFD, FD_CLOEXEC), 0, 0);
  X(fcntl(p[0], F_GETFD), 1, 0);
  int d = fcntl(p[0], F_DUPFD, 20);
  X(d >= 20, 1, 0);
  X(fcntl(d, F_GETFD), 0, 0);
  int d2 = fcntl(p[0], F_DUPFD_CLOEXEC, 30);
  X(d2 >= 30 && fcntl(d2, F_GETFD) == FD_CLOEXEC, 1, 0);
  T(fcntl(p[0], F_DUPFD, -1), -1, EINVAL);
  T(fcntl(p[0], F_DUPFD, 99999999), -1, EINVAL);
  X(fcntl(p[1], F_GETFL) & O_ACCMODE, 1, 0);
  close(d);
  close(d2);
  close(p[0]);
  close(p[1]);

  // sigaction flags, handlers, masks
  struct sigaction sa, old;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = count;
  T(sigaction(SIGUSR1, &sa, &old), 0, 0);
  X(old.sa_handler == SIG_DFL, 1, 0);
  X(signal(SIGUSR1, SIG_IGN) == count, 1, 0);
  X(signal(SIGUSR1, SIG_DFL) == SIG_IGN, 1, 0);
  X(signal(SIGKILL, count) == SIG_ERR, 1, 0);
  X(errno, 0, 0);
  errno = 0;
  T(sigaction(SIGSTOP, &sa, 0), -1, EINVAL);
  sigset_t set, oset;
  sigemptyset(&set);
  sigaddset(&set, SIGUSR1);
  T(sigprocmask(SIG_BLOCK, &set, &oset), 0, 0);
  sigaddset(&set, SIGKILL);
  T(sigprocmask(SIG_BLOCK, &set, 0), 0, 0);
  T(sigprocmask(SIG_SETMASK, &oset, &set), 0, 0);
  X(sigismember(&set, SIGKILL), 0, 0);
  X(sigismember(&set, SIGUSR1), 1, 0);
  X(sigismember(&set, 99), 0, 0);
  errno = 0;
  // sigaltstack
  stack_t ss, oss;
  static char altstack[32768];
  ss.ss_sp = altstack;
  ss.ss_size = sizeof altstack;
  ss.ss_flags = 0;
  T(sigaltstack(&ss, &oss), 0, 0);
  X(oss.ss_flags, 4, 0);
  T(sigaltstack(0, &oss), 0, 0);
  X(oss.ss_sp == altstack && oss.ss_size == sizeof altstack && oss.ss_flags == 0, 1, 0);
  ss.ss_size = 1024;
  T(sigaltstack(&ss, 0), -1, 12);
  ss.ss_size = sizeof altstack;
  ss.ss_flags = 7;
  T(sigaltstack(&ss, 0), -1, EINVAL);
  ss.ss_flags = SS_DISABLE;
  T(sigaltstack(&ss, 0), 0, 0);

  // time
  struct timespec ts = {0, 1000000000};
  T(nanosleep(&ts, 0), -1, EINVAL);
  ts.tv_sec = -1;
  ts.tv_nsec = 0;
  T(nanosleep(&ts, 0), -1, EINVAL);
  ts.tv_sec = 0;
  ts.tv_nsec = 1000000;
  T(nanosleep(&ts, 0), 0, 0);
  T(clock_gettime(99, &ts), -1, EINVAL);
  T(gettimeofday(&tv, 0), 0, 0);

  // ids and system information
  struct utsname u;
  T(uname(&u), 0, 0);
  X(strcmp(u.sysname, "Darwin"), 0, 0);
  X(strlen(u.release) > 0 && strlen(u.machine) > 0, 1, 0);
  X(getpid() > 1 && getppid() >= 0, 1, 0);
  T(setpgid(99999, 0), -1, 3);
  T(getpgid(99999), -1, 3);
  T(getsid(99999), -1, 3);
  X(gethostname(buf, sizeof buf), 0, 0);
  T(getrlimit(99, (struct rlimit[1]){0}), -1, EINVAL);

  if (!getenv("PROBE") && !failed)
    puts("proc-errno: ok");
  return failed;
}
