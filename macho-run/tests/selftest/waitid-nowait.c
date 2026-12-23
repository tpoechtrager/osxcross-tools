/* waitid() with WNOWAIT leaves the child waitable. The output is that of macOS 26. */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static void look(const char* what, idtype_t type, id_t id, int options, pid_t child) {
  siginfo_t si;
  memset(&si, 0, sizeof si);
  errno = 0;
  int r = waitid(type, id, &si, options);
  printf("%s: %d %d child=%d code=%d status=%d\n", what, r, r ? errno : 0, si.si_pid == child, si.si_code, si.si_status);
}

int main(void) {
  int p[2];
  char c;
  if (pipe(p))
    return 1;
  pid_t pid = fork();
  if (!pid) {
    close(p[1]);
    read(p[0], &c, 1);
    _exit(7);
  }
  close(p[0]);
  look("running", P_PID, pid, WEXITED | WNOHANG | WNOWAIT, pid);
  close(p[1]);
  look("exited", P_PID, pid, WEXITED | WNOWAIT, pid);
  look("again", P_ALL, 0, WEXITED | WNOWAIT, pid);
  look("reaped", P_PID, pid, WEXITED, pid);
  look("gone", P_PID, pid, WEXITED | WNOHANG | WNOWAIT, pid);

  pid = fork();
  if (!pid) {
    raise(SIGKILL);
    _exit(0);
  }
  look("killed", P_PID, pid, WEXITED | WNOWAIT, pid);
  int st = 0;
  pid_t r = waitpid(pid, &st, 0);
  printf("waitpid: %d signal=%d\n", r == pid, WTERMSIG(st));
  return 0;
}
