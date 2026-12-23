/* Signals with their default action that the program blocks: one from another process stays pending and acts when the
   program unblocks it. A background process that blocks SIGTTOU takes the terminal, as a shell does for a job, and one
   that blocks SIGTTIN gets EIO from read. The exit code is the number of the first check that fails. */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>
#include <util.h>
#include "watchos-processes.h"

static int n;
#define CHECK(c)                                                                                                       \
  do {                                                                                                                 \
    n++;                                                                                                               \
    if (!(c)) {                                                                                                        \
      fprintf(stderr, "check %d: %s (line %d), errno %d\n", n, #c, __LINE__, errno);                                   \
      return n;                                                                                                        \
    }                                                                                                                  \
  } while (0)

static int block(int how, int a, int b) {
  sigset_t s;
  sigemptyset(&s);
  sigaddset(&s, a);
  sigaddset(&s, b);
  return sigprocmask(how, &s, NULL);
}

static int terminal(void) { /* the leader of a session with a terminal */
  int st, tty = dup(0); /* macho-run refuses tcsetpgrp for the standard descriptors */

  CHECK(tty > 2);
  for (int i = 0; i < 20; i++) {
    int go[2];
    char c;
    CHECK(pipe(go) == 0);
    pid_t pid = fork();
    if (pid == 0) {
      setpgid(0, 0);
      block(SIG_BLOCK, SIGTTOU, SIGTTIN);
      close(go[1]);
      if (read(0, &c, 1) != -1 || errno != EIO)
        _exit(1);
      if (tcsetpgrp(tty, getpgrp()) || tcgetpgrp(tty) != getpgrp())
        _exit(2);
      _exit(33);
    }
    CHECK(pid > 0 && waitpid(pid, &st, WUNTRACED) == pid);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 33);
    block(SIG_BLOCK, SIGTTOU, SIGTTOU);
    CHECK(tcsetpgrp(tty, getpgrp()) == 0);
    block(SIG_UNBLOCK, SIGTTOU, SIGTTOU);
    close(go[0]);
    close(go[1]);
  }

  pid_t pid = fork(); /* not blocked: the process stops */
  if (pid == 0) {
    setpgid(0, 0);
    tcsetpgrp(tty, getpgrp());
    _exit(34);
  }
  CHECK(waitpid(pid, &st, WUNTRACED) == pid && WIFSTOPPED(st) && WSTOPSIG(st) == SIGTTOU);
  CHECK(kill(pid, SIGKILL) == 0 && waitpid(pid, &st, 0) == pid && WIFSIGNALED(st));
  return 0;
}

int main(void) {
  sigset_t p;
  int st, fd, ready[2];
  char c;
  pid_t parent = getpid(), pid;

  CHECK(block(SIG_BLOCK, SIGTERM, SIGTSTP) == 0);
  pid = fork();
  if (pid == 0) {
    kill(parent, SIGTERM);
    kill(parent, SIGTSTP);
    _exit(0);
  }
  CHECK(waitpid(pid, &st, 0) == pid && st == 0);
  for (int i = 0; i < 1000 && (sigpending(&p), !sigismember(&p, SIGTERM) || !sigismember(&p, SIGTSTP)); i++)
    usleep(1000);
  CHECK(sigismember(&p, SIGTERM) && sigismember(&p, SIGTSTP));
  signal(SIGTERM, SIG_IGN); /* drops it */
  signal(SIGTSTP, SIG_IGN);
  signal(SIGTERM, SIG_DFL);
  signal(SIGTSTP, SIG_DFL);
  CHECK(sigpending(&p) == 0 && !sigismember(&p, SIGTERM));
  CHECK(block(SIG_UNBLOCK, SIGTERM, SIGTSTP) == 0);

  CHECK(pipe(ready) == 0);
  pid = fork();
  if (pid == 0) {
    block(SIG_BLOCK, SIGTERM, SIGTERM);
    write(ready[1], "r", 1);
    do {
      usleep(1000);
      sigpending(&p);
    } while (!sigismember(&p, SIGTERM));
    block(SIG_UNBLOCK, SIGTERM, SIGTERM);
    _exit(1);
  }
  CHECK(read(ready[0], &c, 1) == 1 && kill(pid, SIGTERM) == 0);
  CHECK(waitpid(pid, &st, 0) == pid && WIFSIGNALED(st) && WTERMSIG(st) == SIGTERM);
  pid = fork(); /* no longer blocked: it ends at once */
  if (pid == 0) {
    block(SIG_BLOCK, SIGTERM, SIGTERM);
    block(SIG_UNBLOCK, SIGTERM, SIGTERM);
    write(ready[1], "r", 1);
    for (;;)
      usleep(1000);
  }
  CHECK(read(ready[0], &c, 1) == 1 && kill(pid, SIGTERM) == 0);
  CHECK(waitpid(pid, &st, 0) == pid && WIFSIGNALED(st) && WTERMSIG(st) == SIGTERM);

  pid = forkpty(&fd, NULL, NULL, NULL);
  if (pid == 0) {
    n = 100;
    _exit(terminal());
  }
  CHECK(pid > 0);
  while (read(fd, &c, 1) == 1)
    fputc(c, stderr);
  CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st));
  if (WEXITSTATUS(st))
    return WEXITSTATUS(st);
  puts("signal-blocked: ok");
  return 0;
}
