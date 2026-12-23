/* Settings of the terminal that macho-run was started on. tests/tty-host.py runs one mode per pseudo terminal and
   checks the settings of that terminal from outside. Exit status 0, or the number of the failed check. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

extern char** environ;

/* No echo and one key at a time; ISIG stays, so that Ctrl+C and Ctrl+Z still signal. */
static int quiet(int fd) {
  struct termios t;

  if (tcgetattr(fd, &t) != 0)
    return 1;
  t.c_lflag &= ~(ECHO | ICANON);
  t.c_cc[VMIN] = 1;
  t.c_cc[VTIME] = 0;
  return tcsetattr(fd, TCSANOW, &t) != 0;
}

static int echoes(int fd) {
  struct termios t;

  return tcgetattr(fd, &t) == 0 ? (t.c_lflag & ECHO) != 0 : -1;
}

static void say(const char* text) {
  write(1, text, strlen(text));
}

static void wait_key(void) {
  char c;

  say("ready\n");
  while (read(0, &c, 1) < 0 && errno == EINTR) {
  }
}

static int status_of(pid_t pid) {
  int status = -1;

  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  return WIFEXITED(status) ? WEXITSTATUS(status) : 100;
}

/* A new macho-run that runs this program again. */
static int nested(const char* self, const char* mode) {
  pid_t pid;
  char* argv[] = {(char*)self, (char*)mode, NULL};

  return posix_spawn(&pid, self, NULL, NULL, argv, environ) == 0 ? status_of(pid) : 101;
}

/* The same with a host shell and an empty environment in between. */
static int nested_by_shell(const char* self, const char* loader, const char* mode) {
  pid_t pid = fork();

  if (pid == 0) {
    execl("/bin/sh", "sh", "-c", "env -i $1 \"$2\" \"$3\"; exit $?", "sh", loader, self, mode, (char*)NULL);
    _exit(102);
  }
  return pid > 0 ? status_of(pid) : 103;
}

static volatile sig_atomic_t got;

static void note(int sig) {
  got = sig;
}

static void handle(int sig, int flags) {
  struct sigaction sa;

  memset(&sa, 0, sizeof sa);
  sa.sa_handler = note;
  sa.sa_flags = flags;
  sigaction(sig, &sa, NULL);
}

static int leave(const char* how) {
  if (quiet(0))
    return 2;
  if (!strcmp(how, "exit"))
    return 0;
  if (!strcmp(how, "abort"))
    abort();
  if (!strcmp(how, "segv"))
    return *(volatile char*)8;
  if (!strcmp(how, "kill"))
    raise(SIGKILL);
  if (!strcmp(how, "term"))
    raise(SIGTERM);
  if (!strcmp(how, "spin")) {
    say("ready\n");
    for (;;)
      got++;
  }
  if (!strcmp(how, "loop"))
    for (;;)
      got++;
  wait_key(); /* "wait": the host side ends the run, with a signal or by --timeout */
  return 3;
}

int main(int argc, char** argv) {
  const char* mode = argc > 1 ? argv[1] : "";
  struct termios t;

  if (!strcmp(mode, "raw")) { /* single keys, and the settings stay raw until the end */
    char c = 0;

    if (tcgetattr(0, &t) != 0 || !(t.c_lflag & ICANON))
      return 1;
    cfmakeraw(&t);
    if (tcsetattr(0, TCSAFLUSH, &t) != 0 || echoes(0) != 0 || echoes(1) != 0 || echoes(2) != 0)
      return 2;
    say("ready\n");
    if (read(0, &c, 1) != 1 || c != 'x')
      return 3;
    say("got x\n");
    return tcdrain(1) || tcflush(0, TCIFLUSH) || tcflow(1, TCOON) || tcgetpgrp(0) != getpgrp() ||
           tcsetpgrp(0, getpgrp()) || ioctl(0, TIOCSETA, &t);
  }

  if (!strcmp(mode, "devtty")) {
    int fd = open("/dev/tty", O_RDWR);

    return fd < 0 || quiet(fd) || echoes(fd) != 0;
  }

  if (!strcmp(mode, "keep")) { /* the host side looks at the terminal while the program waits */
    if (tcgetattr(0, &t) != 0 || t.c_cc[VQUIT] == 0)
      return 1;
    t.c_cc[VQUIT] = _POSIX_VDISABLE;
    if (tcsetattr(0, TCSANOW, &t) != 0 || tcgetattr(0, &t) != 0 || t.c_cc[VQUIT] != _POSIX_VDISABLE)
      return 2;
    wait_key();
    return 0;
  }

  if (!strcmp(mode, "leave"))
    return argc > 2 ? leave(argv[2]) : 100;

  if (!strcmp(mode, "quiet"))
    return quiet(0);

  if (!strcmp(mode, "is-quiet"))
    return echoes(0) != 0;

  if (!strcmp(mode, "fork")) { /* a forked child leaves its settings */
    pid_t pid = fork();

    if (pid == 0)
      _exit(quiet(0));
    if (status_of(pid) != 0 || echoes(0) != 0)
      return 1;
    wait_key();
    return echoes(0) != 0;
  }

  if (!strcmp(mode, "nested") || !strcmp(mode, "nested-shell")) { /* and so does a nested macho-run */
    const char* loader = getenv("LOADER");

    if (!strcmp(mode, "nested") ? nested(argv[0], "quiet") : !loader || nested_by_shell(argv[0], loader, "quiet"))
      return 1;
    if (echoes(0) != 0)
      return 2;
    if (nested(argv[0], "is-quiet"))
      return 3;
    wait_key();
    return echoes(0) != 0;
  }

  if (!strcmp(mode, "exec")) { /* the settings from before the first change survive an execve */
    char* next[] = {argv[0], (char*)"after-exec", NULL};

    if (quiet(0))
      return 1;
    execv(argv[0], next);
    return 2;
  }

  if (!strcmp(mode, "after-exec"))
    return echoes(0) != 0 || quiet(0);

  if (!strcmp(mode, "winch")) {
    struct winsize ws;

    handle(SIGWINCH, 0);
    if (quiet(0))
      return 1;
    say("ready\n");
    while (!got)
      pause();
    return ioctl(0, TIOCGWINSZ, &ws) != 0 || ws.ws_row != 41 || ws.ws_col != 133;
  }

  if (!strcmp(mode, "stop")) { /* stopped by Ctrl+Z with its settings, without a handler */
    if (quiet(0))
      return 1;
    wait_key();
    return echoes(0) != 0;
  }

  if (!strcmp(mode, "stop-handle")) { /* as vim: put the settings back, stop, and take them again */
    struct termios cooked;

    handle(SIGTSTP, 0);
    if (tcgetattr(0, &cooked) != 0 || quiet(0))
      return 1;
    say("ready\n");
    while (!got)
      pause();
    if (tcsetattr(0, TCSANOW, &cooked) != 0)
      return 2;
    signal(SIGTSTP, SIG_DFL);
    raise(SIGTSTP);
    if (quiet(0))
      return 3;
    wait_key();
    return echoes(0) != 0;
  }

  if (!strcmp(mode, "stop-bg")) { /* stopped, continued in the background, and ends there */
    handle(SIGCONT, 0);
    if (quiet(0))
      return 1;
    say("ready\n");
    while (!got)
      pause();
    return 0;
  }

  if (!strcmp(mode, "stop-ignore")) {
    signal(SIGTSTP, SIG_IGN);
    if (quiet(0))
      return 1;
    wait_key();
    return 0;
  }

  /* The modes below start in the background. */
  if (!strcmp(mode, "bg-stop")) /* SIGTTOU stops the program; in the foreground the call succeeds */
    return quiet(0) || echoes(0) != 0;

  if (!strcmp(mode, "bg-ignore") || !strcmp(mode, "bg-block")) {
    sigset_t set;

    sigemptyset(&set);
    sigaddset(&set, SIGTTOU);
    if (!strcmp(mode, "bg-block"))
      sigprocmask(SIG_BLOCK, &set, NULL);
    else
      signal(SIGTTOU, SIG_IGN);
    return quiet(0) || echoes(0) != 0;
  }

  if (!strcmp(mode, "bg-handle")) {
    handle(SIGTTOU, 0);
    if (tcgetattr(0, &t) != 0)
      return 1;
    errno = 0;
    return tcsetattr(0, TCSANOW, &t) != -1 || errno != EINTR || got != SIGTTOU;
  }

  return 100;
}
