/* A program that is started with an argv[0] other than its path, which does not change getprogname, and with signals that its parent ignores. The .expected
   file is the output on macOS 27. */
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

static const char* handling(int sig) {
  struct sigaction sa;

  sigaction(sig, NULL, &sa);
  return sa.sa_handler == SIG_IGN ? "ignored" : sa.sa_handler == SIG_DFL ? "default" : "handler";
}

static void handler(int sig) {
  (void)sig;
}

int main(int argc, char** argv) {
  char* args[] = {"other name", "child", NULL};
  char* login[] = {"-login", "last", NULL};
  int status;
  pid_t pid;

  if (argc > 1 && (!strcmp(argv[1], "child") || !strcmp(argv[1], "last"))) {
    printf("%s: %s HUP %s, INT %s, USR1 %s, PIPE %s, CHLD %s\n", argv[1], argv[0], handling(SIGHUP), handling(SIGINT),
           handling(SIGUSR1), handling(SIGPIPE), handling(SIGCHLD));
    printf("name %s\n", strrchr(argv[0], '/') || strcmp(getprogname(), argv[0]) ? "of the file" : "of argv[0]");
    fflush(stdout);
    return 0;
  }

  signal(SIGHUP, SIG_IGN);
  signal(SIGINT, SIG_DFL);
  signal(SIGUSR1, handler);
  signal(SIGPIPE, SIG_IGN);

  if (posix_spawn(&pid, argv[0], NULL, NULL, args, environ) || waitpid(pid, &status, 0) != pid)
    return 1;
  printf("status %d\n", status);
  fflush(stdout);

  signal(SIGPIPE, SIG_DFL);
  execv(argv[0], login);
  return 1;
}
