/* A program whose parent ignores SIGCHLD: the signal is ignored, but the program can wait for its children. The .expected
   file is the output on macOS 27. */
#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>

extern char** environ;

static void run(const char* what) {
  char* args[] = {(char*)"sh", (char*)"-c", (char*)"exit 3", NULL};
  int status = -1;
  pid_t pid, r;

  if (posix_spawn(&pid, "/bin/sh", NULL, NULL, args, environ)) {
    printf("%s: no child\n", what);
    return;
  }

  r = waitpid(pid, &status, 0);
  printf("%s: %s, status %d\n", what, r == pid ? "found" : strerror(errno), status);
}

int main(void) {
  struct sigaction sa;

  sigaction(SIGCHLD, NULL, &sa);
  printf("SIGCHLD %s\n", sa.sa_handler == SIG_IGN ? "ignored" : "not ignored");
  run("at the start");
  signal(SIGCHLD, SIG_IGN);
  run("ignored by the program");
  return 0;
}
