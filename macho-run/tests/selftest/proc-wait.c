// waitpid, wait3 and wait4 as on Darwin: WNOHANG, WUNTRACED, WCONTINUED, -1 and process groups, the status of
// stopped and signaled children with Darwin's signal numbers, and the resource usage of children in Darwin's
// units. The children are /bin/sh. The exit code is the number of the first failed check.
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
// Declared here: the iOS 4.2 SDK has no spawn.h.
typedef void* posix_spawn_file_actions_t;
int posix_spawn(int*, const char*, const posix_spawn_file_actions_t*, void* const*, char* const[], char* const[]);
int posix_spawn_file_actions_init(posix_spawn_file_actions_t*);
int posix_spawn_file_actions_destroy(posix_spawn_file_actions_t*);
int posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t*, int, int);
int posix_spawnattr_init(void**);
int posix_spawnattr_destroy(void**);
int posix_spawnattr_setflags(void**, short);
int posix_spawnattr_setpgroup(void**, pid_t);
pid_t test_wait3(int*, int, struct rusage*) __asm__("_wait3");
#define SETPGROUP 0x2
extern char** environ;

static int n;
#define CHECK(c)                                                                                   \
  do {                                                                                             \
    n++;                                                                                           \
    if (!(c)) {                                                                                    \
      fprintf(stderr, "proc-wait: check %d failed (line %d)\n", n, __LINE__);                      \
      return n;                                                                                    \
    }                                                                                              \
  } while (0)

static pid_t sh(const char* cmd, posix_spawn_file_actions_t* fa, void** attr) {
  pid_t pid;
  char* argv[] = {"sh", "-c", (char*)cmd, 0};
  return posix_spawn(&pid, "/bin/sh", fa, attr, argv, environ) ? -1 : pid;
}

int main(void) {
  int st, p[2];
  pid_t pid, a, b;
  char cmd[64];

  // WNOHANG while the child waits for its input, then the status once it ended.
  posix_spawn_file_actions_t fa;
  CHECK(pipe(p) == 0 && fcntl(p[1], F_SETFD, FD_CLOEXEC) == 0);
  CHECK(posix_spawn_file_actions_init(&fa) == 0 && posix_spawn_file_actions_adddup2(&fa, p[0], 0) == 0);
  pid = sh("read x; exit 4", &fa, 0);
  posix_spawn_file_actions_destroy(&fa);
  close(p[0]);
  CHECK(pid > 0 && waitpid(pid, &st, WNOHANG) == 0);
  close(p[1]);
  CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 4);
  CHECK(waitpid(-1, &st, WNOHANG) == -1 && errno == ECHILD);
  CHECK(waitpid(-1, &st, 0x100) == -1 && errno == EINVAL);

  // -1 waits for any child; -pgid for the children of a process group.
  a = sh("exit 3", 0, 0);
  b = sh("exit 5", 0, 0);
  int seen = 0;
  for (int i = 0; i < 2; i++) {
    pid = waitpid(-1, &st, 0);
    CHECK(WIFEXITED(st));
    if (pid == a && WEXITSTATUS(st) == 3)
      seen |= 1;
    if (pid == b && WEXITSTATUS(st) == 5)
      seen |= 2;
  }
  CHECK(seen == 3);
  void* attr;
  CHECK(posix_spawnattr_init(&attr) == 0 && posix_spawnattr_setflags(&attr, SETPGROUP) == 0 &&
        posix_spawnattr_setpgroup(&attr, 0) == 0);
  b = sh("exit 6", 0, 0);
  a = sh("exit 7", 0, &attr);
  posix_spawnattr_destroy(&attr);
  CHECK(a > 0 && waitpid(-a, &st, 0) == a && WEXITSTATUS(st) == 7);
  CHECK(waitpid(b, &st, 0) == b && WEXITSTATUS(st) == 6);

  // Stopped (WUNTRACED), continued (WCONTINUED) and signaled children. SIGSTOP is 17 on Darwin, SIGCONT 19,
  // SIGUSR1 30, SIGBUS 10. (The kernel discards SIGTSTP in an orphaned process group, as under ssh.)
  // The child waits for its input after SIGCONT: an exit would hide the continued state.
  CHECK(pipe(p) == 0 && fcntl(p[1], F_SETFD, FD_CLOEXEC) == 0);
  CHECK(posix_spawn_file_actions_init(&fa) == 0 && posix_spawn_file_actions_adddup2(&fa, p[0], 0) == 0);
  pid = sh("kill -STOP $$; read x; exit 8", &fa, 0);
  posix_spawn_file_actions_destroy(&fa);
  close(p[0]);
  CHECK(waitpid(pid, &st, WUNTRACED) == pid && WIFSTOPPED(st) && WSTOPSIG(st) == 17 && SIGSTOP == 17);
  CHECK(!WIFCONTINUED(st) && !WIFSIGNALED(st) && !WIFEXITED(st));
  snprintf(cmd, sizeof(cmd), "kill -CONT %d", (int)pid);
  a = sh(cmd, 0, 0);
  CHECK(waitpid(a, &st, 0) == a && WIFEXITED(st) && WEXITSTATUS(st) == 0);
  CHECK(waitpid(pid, &st, WCONTINUED) == pid && WIFCONTINUED(st) && !WIFSTOPPED(st));
  close(p[1]);
  CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 8);
  pid = sh("kill -KILL $$", 0, 0);
  CHECK(waitpid(pid, &st, 0) == pid && WIFSIGNALED(st) && WTERMSIG(st) == SIGKILL);
  pid = sh("kill -USR1 $$", 0, 0);
  CHECK(waitpid(pid, &st, 0) == pid && WIFSIGNALED(st) && WTERMSIG(st) == SIGUSR1 && SIGUSR1 == 30);
  pid = sh("ulimit -c 0; kill -BUS $$", 0, 0);
  CHECK(waitpid(pid, &st, 0) == pid && WIFSIGNALED(st) && WTERMSIG(st) == SIGBUS && SIGBUS == 10);

  // wait4 and wait3 with the resource usage of the child: ru_maxrss in bytes (a shell needs more than 200 KB).
  struct rusage ru;
  const char* busy = "i=0; while [ $i -lt 20000 ]; do i=$((i+1)); done";
  pid = sh(busy, 0, 0);
  memset(&ru, 0, sizeof(ru));
  CHECK(wait4(pid, &st, 0, &ru) == pid && WIFEXITED(st));
  CHECK(ru.ru_utime.tv_sec + ru.ru_stime.tv_sec > 0 || ru.ru_utime.tv_usec + ru.ru_stime.tv_usec > 0);
  CHECK(ru.ru_utime.tv_usec < 1000000 && ru.ru_stime.tv_usec < 1000000);
  CHECK(ru.ru_maxrss > 200000);
  pid = sh("exit 9", 0, 0);
  memset(&ru, 0xff, sizeof(ru));
  CHECK(test_wait3(&st, 0, &ru) == pid && WEXITSTATUS(st) == 9 && ru.ru_maxrss > 200000);
  CHECK(getrusage(RUSAGE_CHILDREN, &ru) == 0 && ru.ru_maxrss > 200000);
  CHECK(ru.ru_utime.tv_sec + ru.ru_stime.tv_sec > 0 || ru.ru_utime.tv_usec + ru.ru_stime.tv_usec > 0);
  CHECK(getrusage(RUSAGE_SELF, &ru) == 0 && ru.ru_maxrss > 0);
  CHECK(getrusage(5, &ru) == -1 && errno == EINVAL);
  puts("proc-wait: ok");
  return 0;
}
