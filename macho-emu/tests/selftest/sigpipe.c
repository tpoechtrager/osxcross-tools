// SIGPIPE: a write to a pipe or socket that nothing reads fails with EPIPE and raises SIGPIPE (Darwin: also for
// writev, and for a socket unless it has SO_NOSIGPIPE). MODE=default: the default action ends the program by SIGPIPE.
// The exit code is the number of the first failed check.
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

static int n;
#define CHECK(c)                                                                                 \
  do {                                                                                           \
    n++;                                                                                         \
    if (!(c)) {                                                                                  \
      fprintf(stderr, "check %d failed, line %d, errno %d\n", n, __LINE__, errno);                \
      return n;                                                                                  \
    }                                                                                            \
  } while (0)

static volatile int hits, code, from;

static void handler(int sig, siginfo_t* si, void* uc) {
  (void)uc;
  hits++;
  code = si->si_code;
  from = si->si_pid;
}

int main(void) {
  int p[2], s[2];
  const char* mode = getenv("MODE");

  CHECK(pipe(p) == 0);
  close(p[0]);
  if (mode && !strcmp(mode, "default")) {
    signal(SIGPIPE, SIG_DFL);
    write(p[1], "x", 1);
    return 99; // not reached
  }

  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = handler;
  sa.sa_flags = SA_SIGINFO;
  CHECK(sigaction(SIGPIPE, &sa, 0) == 0);
  errno = 0;
  CHECK(write(p[1], "x", 1) == -1 && errno == EPIPE && hits == 1);
  CHECK(code == 0 && from == getpid());
  struct iovec v = {"x", 1};
  errno = 0;
  CHECK(writev(p[1], &v, 1) == -1 && errno == EPIPE && hits == 2);

  // ignored: only the error
  signal(SIGPIPE, SIG_IGN);
  errno = 0;
  CHECK(write(p[1], "x", 1) == -1 && errno == EPIPE && hits == 2);

  // blocked: the signal waits and arrives at the unblock
  sigset_t set, pend;
  sigemptyset(&set);
  sigaddset(&set, SIGPIPE);
  CHECK(sigaction(SIGPIPE, &sa, 0) == 0 && sigprocmask(SIG_BLOCK, &set, 0) == 0);
  errno = 0;
  CHECK(write(p[1], "x", 1) == -1 && errno == EPIPE && hits == 2);
  CHECK(sigpending(&pend) == 0 && sigismember(&pend, SIGPIPE) == 1);
  CHECK(sigprocmask(SIG_UNBLOCK, &set, 0) == 0 && hits == 3);
  close(p[1]);

  // sockets: write is like send without MSG_NOSIGNAL. SO_NOSIGPIPE has to be set before the peer closes (Darwin
  // fails setsockopt with EINVAL afterwards).
  int t[2], on = 1;
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0 && socketpair(AF_UNIX, SOCK_STREAM, 0, t) == 0);
  CHECK(setsockopt(t[1], SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on) == 0);
  close(s[0]);
  close(t[0]);
  errno = 0;
  CHECK(write(s[1], "x", 1) == -1 && errno == EPIPE && hits == 4);
  errno = 0;
  CHECK(write(t[1], "x", 1) == -1 && errno == EPIPE && hits == 4);
  puts("sigpipe: ok");
  return 0;
}
