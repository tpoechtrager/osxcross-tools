/* forkpty gives the child a new session with the slave as its controlling terminal: /dev/tty opens and the process group
   of the shell is the foreground group of the terminal. The expected output is what macOS 26 prints. */
#include <stdio.h>
#include <stdlib.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <unistd.h>
#include <util.h>

int main(void) {
  int m;
  pid_t pid = forkpty(&m, NULL, NULL, NULL);

  if (pid == 0) {
    execl("/bin/sh", "sh", "-c",
          "if (: < /dev/tty) 2>/dev/null; then echo opened; else echo not-opened; fi;"
          " p=$(ps -o pgid= -p $$); t=$(ps -o tpgid= -p $$); s=$(ps -o sess= -p $$ 2>/dev/null);"
          " if [ \"$p\" = \"$t\" ]; then echo foreground; else echo background; fi",
          (char*)NULL);
    _exit(127);
  }

  printf("forkpty: %s\n", pid > 0 ? "parent" : "failed");

  char buf[256];
  size_t total = 0;

  for (;;) {
    fd_set set;
    struct timeval tv = {3, 0};

    FD_ZERO(&set);
    FD_SET(m, &set);

    if (select(m + 1, &set, NULL, NULL, &tv) <= 0)
      break;

    ssize_t n = read(m, buf + total, sizeof buf - 1 - total);

    if (n <= 0)
      break;
    total += (size_t)n;
  }

  buf[total] = 0;
  for (size_t i = 0; i < total; i++)
    if (buf[i] == '\r')
      buf[i] = ' ';
  printf("child said: %s", buf);

  int status = -1;

  waitpid(pid, &status, 0);
  printf("child status %d\n", status);
  return 0;
}
