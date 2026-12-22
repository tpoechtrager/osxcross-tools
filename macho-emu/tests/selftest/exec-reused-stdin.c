// A pipe that takes the number of a closed standard input stays open across execv and posix_spawn (bash after
// "exec 0<&-"). The host's /bin/cat reads it. The exit code is the number of the first check that fails.
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

extern char** environ;

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

static int cat(int use_spawn) {
  int in[2], out[2], status = -1;
  char* argv[] = {"cat", 0};
  char buf[8];
  pid_t pid;

  CHECK(pipe(in) == 0 && in[0] == 0 && pipe(out) == 0);
  CHECK(write(in[1], "hi", 2) == 2 && close(in[1]) == 0);
  if (use_spawn) {
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, out[1], 1);
    posix_spawn_file_actions_addclose(&fa, out[0]);
    CHECK(posix_spawn(&pid, "/bin/cat", &fa, 0, argv, environ) == 0);
  } else {
    pid = fork();
    if (pid == 0) {
      dup2(out[1], 1);
      close(out[0]);
      execv("/bin/cat", argv);
      _exit(9);
    }
    CHECK(pid > 0);
  }
  close(out[1]);
  CHECK(read(out[0], buf, sizeof(buf)) == 2 && buf[0] == 'h' && buf[1] == 'i');
  CHECK(waitpid(pid, &status, 0) == pid && status == 0);
  CHECK(close(out[0]) == 0 && close(0) == 0);
  return 0;
}

int main(void) {
  int r;

  CHECK(close(0) == 0);
  if ((r = cat(0)) != 0)
    return r;
  return cat(1);
}
