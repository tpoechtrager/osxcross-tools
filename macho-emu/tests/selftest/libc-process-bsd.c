// daemon, getsubopt, readpassphrase, execvP, psignal, the XSI signal functions, getpeereid, sockatmark and tcgetsid.
// The exit code is the number of the first check that fails.
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <readpassphrase.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include <util.h>

// watchOS and tvOS mark fork, daemon, forkpty and execvP unavailable; the C library has them there as well.
extern pid_t any_fork(void) __asm("_fork");
extern int any_daemon(int, int) __asm("_daemon");
extern int any_execvP(const char*, const char*, char* const[]) __asm("_execvP");
extern pid_t any_forkpty(int*, char*, struct termios*, struct winsize*) __asm("_forkpty");

#ifndef RPP_STDIN // the iPhoneOS 4.2 SDK
#define RPP_STDIN 0x20
#endif

static int n;
#define CHECK(c) do { n++; if (!(c)) { fprintf(stderr, "check %d failed: errno %d\n", n, errno); return n; } } while (0)

static volatile int got;
static void handler(int s) { got = s; }

static int child_status(pid_t pid) {
  int st = -1;

  while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {
  }

  return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int check_subopt(void) {
  static char* const tokens[] = {"ro", "size", 0};
  char opts[] = "ro,size=12, bogus=1";
  char *p = opts, *value;

  CHECK(getsubopt(&p, tokens, &value) == 0 && !value && !strcmp(suboptarg, "ro"));
  CHECK(getsubopt(&p, tokens, &value) == 1 && !strcmp(value, "12"));
  CHECK(getsubopt(&p, tokens, &value) == -1 && !strcmp(suboptarg, "bogus") && !strcmp(value, "1"));
  CHECK(getsubopt(&p, tokens, &value) == -1 && !suboptarg);
  return 0;
}

static int check_signals(void) {
  sigset_t m;
  struct sigaction a;

  CHECK(sigset(SIGUSR1, handler) == SIG_DFL);
  raise(SIGUSR1);
  CHECK(got == SIGUSR1);
  CHECK(sighold(SIGUSR1) == 0);
  got = 0;
  raise(SIGUSR1);
  CHECK(got == 0);
  CHECK(sigpause(SIGUSR1) == -1 && errno == EINTR && got == SIGUSR1);
  sigprocmask(SIG_BLOCK, 0, &m);
  CHECK(sigismember(&m, SIGUSR1)); // the mask of before sigpause
  CHECK(sigset(SIGUSR1, SIG_HOLD) == SIG_HOLD);
  CHECK(sigrelse(SIGUSR1) == 0);
  CHECK(sigset(SIGUSR1, SIG_HOLD) == handler);
  CHECK(sigset(SIGUSR1, handler) == SIG_HOLD);
  sigprocmask(SIG_BLOCK, 0, &m);
  CHECK(!sigismember(&m, SIGUSR1));
  CHECK(sigignore(SIGUSR1) == 0 && sigaction(SIGUSR1, 0, &a) == 0 && a.sa_handler == SIG_IGN);
  CHECK(sighold(0) == -1 && errno == EINVAL);
  CHECK(sigrelse(NSIG) == -1 && errno == EINVAL);
  CHECK(sigignore(SIGKILL) == -1 && errno == EINVAL);
  CHECK(sigset(SIGSTOP, handler) == SIG_ERR && errno == EINVAL);

  // psignal writes to the descriptor 2.
  int p[2], saved = dup(2);
  char buf[100] = {0};

  CHECK(pipe(p) == 0 && dup2(p[1], 2) == 2);
  psignal(SIGHUP, "name");
  psignal(SIGTERM, 0);
  dup2(saved, 2);
  CHECK(read(p[0], buf, sizeof buf - 1) > 0 && !strcmp(buf, "name: Hangup\nTerminated\n"));
  close(p[0]), close(p[1]), close(saved);
  return 0;
}

static int check_sockets(void) {
  int s[2], p[2];
  uid_t u = -1;
  gid_t g = -1;

  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0);
  CHECK(getpeereid(s[0], &u, &g) == 0 && u == geteuid() && g == getegid());
  close(s[0]), close(s[1]);
  CHECK(getpeereid(s[0], &u, &g) == -1 && errno == EBADF);
  CHECK(pipe(p) == 0 && getpeereid(p[0], &u, &g) == -1 && errno == ENOTSOCK);
  close(p[0]), close(p[1]);
  s[0] = socket(AF_UNIX, SOCK_STREAM, 0);
  CHECK(getpeereid(s[0], &u, &g) == -1 && errno == ENOTCONN);
  close(s[0]);

  // Out-of-band data of a TCP connection: the mark is after the bytes sent before it.
  struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  socklen_t len = sizeof a;
  int l = socket(AF_INET, SOCK_STREAM, 0), c = socket(AF_INET, SOCK_STREAM, 0);
  char byte;

  CHECK(l >= 0 && bind(l, (struct sockaddr*)&a, len) == 0 && listen(l, 1) == 0);
  CHECK(getsockname(l, (struct sockaddr*)&a, &len) == 0 && connect(c, (struct sockaddr*)&a, len) == 0);
  int conn = accept(l, 0, 0);
  CHECK(conn >= 0 && getpeereid(conn, &u, &g) == -1 && errno == EINVAL);
  CHECK(sockatmark(conn) == 0);
  CHECK(send(c, "a", 1, 0) == 1 && send(c, "!", 1, MSG_OOB) == 1);
  struct pollfd urgent = {conn, POLLPRI, 0};

  CHECK(poll(&urgent, 1, 10000) == 1 && urgent.revents & POLLPRI);
  CHECK(sockatmark(conn) == 0);
  CHECK(recv(conn, &byte, 1, 0) == 1 && byte == 'a');
  CHECK(sockatmark(conn) == 1);
  close(conn), close(c), close(l);
  CHECK(sockatmark(c) == -1 && errno == EBADF);
  return 0;
}

static int check_execvp(void) {
  char* const argv[] = {"sh", "-c", "exit 7", 0};
  pid_t pid = any_fork();

  CHECK(pid >= 0);
  if (!pid) {
    any_execvP("sh", "/nonexistent:/bin", argv);
    _exit(1);
  }
  CHECK(child_status(pid) == 7);
  CHECK(any_execvP("sh", "/nonexistent", argv) == -1 && errno == ENOENT);
  CHECK(any_execvP("", "/bin", argv) == -1 && errno == ENOENT);
  return 0;
}

static int check_daemon(void) {
  int p[2];
  char r = 0;

  CHECK(pipe(p) == 0);
  pid_t pid = any_fork();

  CHECK(pid >= 0);
  if (!pid) {
    close(p[0]);
    if (any_daemon(0, 0))
      _exit(1);
    char cwd[64], c;
    char ok = getsid(0) == getpid() && getcwd(cwd, sizeof cwd) && !strcmp(cwd, "/") && read(0, &c, 1) == 0 &&
                      write(1, "x", 1) == 1
                  ? 'y'
                  : 'n';
    write(p[1], &ok, 1);
    _exit(0);
  }
  close(p[1]);
  CHECK(child_status(pid) == 0); // the first process leaves with _exit(0)
  CHECK(read(p[0], &r, 1) == 1 && r == 'y');
  CHECK(read(p[0], &r, 1) == 0);
  close(p[0]);

  // nochdir and noclose: the directory and the descriptors stay.
  CHECK(pipe(p) == 0 && chdir("/tmp") == 0);
  pid = any_fork();
  CHECK(pid >= 0);
  if (!pid) {
    if (any_daemon(1, 1))
      _exit(1);
    char cwd[64];
    char ok = getcwd(cwd, sizeof cwd) && strcmp(cwd, "/") ? 'y' : 'n';
    write(p[1], &ok, 1);
    _exit(0);
  }
  close(p[1]);
  CHECK(child_status(pid) == 0 && read(p[0], &r, 1) == 1 && r == 'y');
  close(p[0]);
  return 0;
}

static int check_passphrase(void) {
  int p[2], saved = dup(0);
  char buf[8];

  CHECK(pipe(p) == 0 && write(p[1], "abcDEFghij\nxyz\n", 15) == 15);
  CHECK(dup2(p[0], 0) == 0);
  CHECK(readpassphrase("", buf, sizeof buf, RPP_STDIN | RPP_FORCEUPPER) == buf && !strcmp(buf, "ABCDEFG"));
  CHECK(readpassphrase("", buf, sizeof buf, RPP_STDIN) == buf && !strcmp(buf, "xyz"));
  CHECK(readpassphrase("", buf, 0, RPP_STDIN) == 0 && errno == EINVAL);
  dup2(saved, 0);
  close(p[0]), close(p[1]), close(saved);

  pid_t pid = any_fork();

  CHECK(pid >= 0);
  if (!pid) { // without a controlling terminal
    setsid();
    _exit(readpassphrase("", buf, sizeof buf, RPP_REQUIRE_TTY) == 0 && errno == ENOTTY ? 0 : 1);
  }
  CHECK(child_status(pid) == 0);

  // With one: the prompt and the input go through /dev/tty.
  int master;
  char seen[64] = {0};

  pid = any_forkpty(&master, 0, 0, 0);
  CHECK(pid >= 0);
  if (!pid)
    _exit(readpassphrase("Pass:", buf, sizeof buf, RPP_ECHO_OFF) && !strcmp(buf, "Secret") ? 0 : 1);
  for (size_t used = 0; !strstr(seen, "Pass:");) {
    ssize_t r = read(master, seen + used, sizeof seen - 1 - used);

    CHECK(r > 0);
    used += (size_t)r;
  }
  CHECK(write(master, "Secret\n", 7) == 7);
  while (read(master, seen, sizeof seen) > 0) {
  }
  CHECK(child_status(pid) == 0);
  close(master);
  return 0;
}

static int check_tcgetsid(void) {
  int p[2], master, slave;

  CHECK(pipe(p) == 0 && tcgetsid(p[0]) == -1 && errno == ENOTTY);
  CHECK(tcgetsid(1000) == -1 && errno == EBADF);
  close(p[0]), close(p[1]);
  pid_t pid = any_forkpty(&master, 0, 0, 0);
  CHECK(pid >= 0);
  if (!pid) {
    slave = open("/dev/tty", O_RDWR);
    _exit(slave >= 0 && tcgetsid(slave) == getsid(0) ? 0 : 1);
  }
  CHECK(child_status(pid) == 0);
  close(master);
  return 0;
}

int main(void) {
  int (*const parts[])(void) = {check_subopt, check_signals, check_sockets,   check_execvp,
                                check_daemon, check_passphrase, check_tcgetsid};

  for (size_t i = 0; i < sizeof parts / sizeof parts[0]; i++) {
    n = (int)i * 30;
    int r = parts[i]();

    if (r)
      return r;
  }

  return 0;
}
