/* forkpty with a program that writes to its standard output. The expected output is what macOS 26 prints. */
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
    execl("/bin/echo", "echo", "child", (char*)NULL);
    _exit(127);
  }

  printf("forkpty: %s\n", pid > 0 ? "parent" : "failed");

  fd_set set;
  struct timeval tv = {2, 0};
  char buf[64];

  FD_ZERO(&set);
  FD_SET(m, &set);

  if (select(m + 1, &set, NULL, NULL, &tv) > 0) {
    ssize_t n = read(m, buf, sizeof buf);

    printf("child output: %zd bytes:", n);
    for (ssize_t i = 0; i < n; i++)
      printf(" %02x", (unsigned char)buf[i]);
    printf("\n");
  }

  int status = -1;

  waitpid(pid, &status, 0);
  printf("child status %d\n", status);
  close(m);
  return 0;
}
