/* A process that waits for one that is not its child by looking and sleeping, as for a lock file: a child waits for its
   sibling, a child for its parent, and the parent for its grandchild. The other one needs 0.5 s of CPU time, so the
   waiter's 1000 sleeps of 10 ms must take their time. */
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static void work(const char* file) {
  while (clock() < CLOCKS_PER_SEC / 2) {
  }

  fclose(fopen(file, "w"));
}

static int look(const char* file) {
  for (int i = 0; i < 1000; i++) {
    if (!access(file, F_OK))
      return 0;
    usleep(10000);
  }

  printf("%s not found\n", file);
  return 1;
}

static int children(void) {
  int status, r = 0;

  while (wait(&status) > 0)
    r |= status;
  return r != 0;
}

int main(void) {
  alarm(60);
  unlink("poll-sibling.1");
  unlink("poll-sibling.2");
  unlink("poll-sibling.3");

  if (!fork()) {
    work("poll-sibling.1");
    _exit(0);
  }

  if (!fork())
    _exit(look("poll-sibling.1"));

  if (children())
    return 1;

  pid_t child = fork();

  if (!child)
    _exit(look("poll-sibling.2"));

  work("poll-sibling.2");

  if (children())
    return 2;

  if (!fork()) {
    if (!fork()) {
      work("poll-sibling.3");
    }

    _exit(0);
  }

  if (children() || look("poll-sibling.3"))
    return 3;

  unlink("poll-sibling.1");
  unlink("poll-sibling.2");
  unlink("poll-sibling.3");
  puts("ok");
  return 0;
}
