/* The default action of every signal, seen by the parent (exit status, core bit, stop and continue), and the
   SIGCHLD that a parent gets for each change of a child: si_code, si_status, SA_NOCLDSTOP, SA_NOCLDWAIT and SIG_IGN.
   sigdefault.expected is the output of macOS 26. The program starts itself as the child ("child <signal>"). */
#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#include <TargetConditionals.h>

#if TARGET_OS_WATCH /* the watchOS SDK marks posix_spawn and its attributes unavailable; the C library of the emulator has it */
extern int watch_posix_spawn(pid_t*, const char*, const posix_spawn_file_actions_t*, const posix_spawnattr_t*,
                             char* const[], char* const[]) __asm__("_posix_spawn");
extern int watch_attr_init(posix_spawnattr_t*) __asm__("_posix_spawnattr_init");
extern int watch_attr_destroy(posix_spawnattr_t*) __asm__("_posix_spawnattr_destroy");
extern int watch_attr_setflags(posix_spawnattr_t*, short) __asm__("_posix_spawnattr_setflags");
extern int watch_attr_setpgroup(posix_spawnattr_t*, pid_t) __asm__("_posix_spawnattr_setpgroup");
#define posix_spawn watch_posix_spawn
#define posix_spawnattr_init watch_attr_init
#define posix_spawnattr_destroy watch_attr_destroy
#define posix_spawnattr_setflags watch_attr_setflags
#define posix_spawnattr_setpgroup watch_attr_setpgroup
#endif

extern char** environ;
static const char* self;

/* The child of a stop signal waits, once continued, until the parent closes HOLD (the write end of a pipe): the
   parent sees "continued" before the exit, and a SIGCHLD of the exit does not merge with that of SIGCONT. */
static int hold[2] = {-1, -1};

static void release(void) {
  if (hold[1] >= 0)
    close(hold[1]);
  hold[1] = -1;
}

static pid_t start(const char* what, int sig) {
  char num[16], fds[32];
  char* argv[] = {(char*)self, "child", (char*)what, num, fds, 0};
  posix_spawnattr_t a;
  pid_t pid;

  snprintf(num, sizeof num, "%d", sig);
  if (pipe(hold) != 0)
    return -1;
  snprintf(fds, sizeof fds, "%d %d", hold[0], hold[1]);
  posix_spawnattr_init(&a);
  /* A process group of its own whose parent is in the session: the stop signals of the terminal are not dropped. */
  posix_spawnattr_setflags(&a, POSIX_SPAWN_SETPGROUP);
  posix_spawnattr_setpgroup(&a, 0);
  if (posix_spawn(&pid, self, 0, &a, argv, environ) != 0)
    pid = -1;
  posix_spawnattr_destroy(&a);
  close(hold[0]);
  if (sig != SIGSTOP && sig != SIGTSTP && sig != SIGTTIN && sig != SIGTTOU)
    release();
  return pid;
}

static int child(const char* what, int sig, const char* fds) {
  struct rlimit r = {0, 0};
  int in = -1, out = -1;
  char c;

  sscanf(fds, "%d %d", &in, &out);
  close(out);
  setrlimit(RLIMIT_CORE, &r);
  if (!strcmp(what, "raise")) {
    raise(sig);
    while (read(in, &c, 1) < 0 && errno == EINTR)
      ;
  }
  else if (!strcmp(what, "exit"))
    return sig;
  else if (!strncmp(what, "abort", 5)) {
    if (!strcmp(what, "abort-blocked")) {
      sigset_t m;
      sigemptyset(&m);
      sigaddset(&m, SIGABRT);
      sigprocmask(SIG_BLOCK, &m, 0);
    } else if (!strcmp(what, "abort-ignored"))
      signal(SIGABRT, SIG_IGN);
    abort();
  }
  return 0;
}

static void status(int sig, int st) {
  if (WIFEXITED(st))
    printf("%d: exited %d\n", sig, WEXITSTATUS(st));
  else if (WIFSIGNALED(st))
    printf("%d: signaled %d core %d\n", sig, WTERMSIG(st), WCOREDUMP(st) ? 1 : 0);
  else if (WIFSTOPPED(st))
    printf("%d: stopped %d\n", sig, WSTOPSIG(st));
  else
    printf("%d: status 0x%x\n", sig, st);
}

static void defaults(void) {
  for (int sig = 1; sig < 32; sig++) {
    int st;
    pid_t pid = start("raise", sig);

    if (pid < 0 || waitpid(pid, &st, WUNTRACED) != pid) {
      printf("%d: no child\n", sig);
      continue;
    }
    status(sig, st);
    if (WIFSTOPPED(st)) {
      kill(pid, SIGCONT);
      if (waitpid(pid, &st, WCONTINUED) == pid)
        printf("%d: continued %d\n", sig, WIFCONTINUED(st));
      release();
      if (waitpid(pid, &st, 0) == pid)
        status(sig, st);
    }
  }
}

/* abort() without a handler, and with SIGABRT blocked or ignored. */
static void aborts(void) {
  static const char* how[] = {"abort", "abort-blocked", "abort-ignored"};

  for (int k = 0; k < 3; k++) {
    int st;
    pid_t pid = start(how[k], 0);

    if (pid < 0 || waitpid(pid, &st, 0) != pid)
      printf("%s: no child\n", how[k]);
    else if (WIFSIGNALED(st))
      printf("%s: signaled %d\n", how[k], WTERMSIG(st));
    else
      printf("%s: status 0x%x\n", how[k], st);
  }
}

static volatile int chld, chld_code, chld_status, chld_pid;
static void on_chld(int sig, siginfo_t* si, void* uc) {
  (void)sig;
  (void)uc;
  chld++;
  chld_code = si->si_code;
  chld_status = si->si_status;
  chld_pid = si->si_pid;
}

static const char* code_name(int c) {
  switch (c) {
    case CLD_EXITED: return "CLD_EXITED";
    case CLD_KILLED: return "CLD_KILLED";
    case CLD_DUMPED: return "CLD_DUMPED";
    case CLD_STOPPED: return "CLD_STOPPED";
    case CLD_CONTINUED: return "CLD_CONTINUED";
    case CLD_TRAPPED: return "CLD_TRAPPED";
  }
  return "other";
}

static int wait_chld(int n) {
  for (int i = 0; i < 2000 && chld < n; i++)
    usleep(1000);
  return chld >= n;
}

static void report(const char* what, pid_t pid) {
  printf("SIGCHLD %s: %s status %d pid %s\n", what, code_name(chld_code), chld_status,
         chld_pid == pid ? "child" : "other");
}

static void set_chld(void (*h)(int, siginfo_t*, void*), int flags) {
  struct sigaction sa;

  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = h;
  sa.sa_flags = flags;
  sigaction(SIGCHLD, &sa, 0);
}

static void children(void) {
  int st;
  pid_t pid;
  struct sigaction old;

  set_chld(on_chld, SA_SIGINFO | SA_RESTART);
  chld = 0;
  pid = start("exit", 3);
  wait_chld(1);
  report("exit 3", pid);
  waitpid(pid, &st, 0);

  chld = 0;
  pid = start("raise", SIGUSR1);
  wait_chld(1);
  report("raise USR1", pid);
  waitpid(pid, &st, 0);

  chld = 0;
  pid = start("raise", SIGSTOP);
  wait_chld(1);
  report("raise STOP", pid);
  waitpid(pid, &st, WUNTRACED);
  kill(pid, SIGCONT);
  waitpid(pid, &st, WCONTINUED);
  usleep(100000);
  printf("SIGCHLD on continue: %d\n", chld - 1);
  release();
  wait_chld(2);
  report("exit after SIGCONT", pid);
  waitpid(pid, &st, 0);

  /* SA_NOCLDSTOP: no SIGCHLD when the child stops. */
  set_chld(on_chld, SA_SIGINFO | SA_RESTART | SA_NOCLDSTOP);
  sigaction(SIGCHLD, 0, &old);
  printf("SA_NOCLDSTOP: flags 0x%x\n", old.sa_flags);
  chld = 0;
  pid = start("raise", SIGSTOP);
  waitpid(pid, &st, WUNTRACED);
  usleep(100000);
  printf("SA_NOCLDSTOP: SIGCHLD on stop %d\n", chld);
  kill(pid, SIGCONT);
  release();
  waitpid(pid, &st, 0);
  wait_chld(1);

  /* SA_NOCLDWAIT and SIG_IGN: the child leaves no status to wait for. */
  set_chld(on_chld, SA_SIGINFO | SA_NOCLDWAIT);
  sigaction(SIGCHLD, 0, &old);
  printf("SA_NOCLDWAIT: flags 0x%x\n", old.sa_flags);
  chld = 0;
  pid = start("exit", 4);
  errno = 0;
  int r = waitpid(pid, &st, 0);
  printf("SA_NOCLDWAIT: waitpid %s errno %d, SIGCHLD %d\n", r == pid ? "child" : r < 0 ? "-1" : "other", r < 0 ? errno : 0,
         wait_chld(1));

  set_chld((void (*)(int, siginfo_t*, void*))SIG_IGN, 0);
  sigaction(SIGCHLD, 0, &old);
  printf("SIG_IGN: flags 0x%x\n", old.sa_flags);
  pid = start("exit", 5);
  errno = 0;
  r = waitpid(pid, &st, 0);
  printf("SIG_IGN: waitpid %s errno %d\n", r == pid ? "child" : r < 0 ? "-1" : "other", r < 0 ? errno : 0);

  set_chld((void (*)(int, siginfo_t*, void*))SIG_DFL, 0);
  sigaction(SIGCHLD, 0, &old);
  printf("SIG_DFL: flags 0x%x\n", old.sa_flags);
}

int main(int argc, char** argv) {
  self = argv[0];
  if (argc > 4 && !strcmp(argv[1], "child"))
    return child(argv[2], atoi(argv[3]), argv[4]);
  setvbuf(stdout, 0, _IONBF, 0);
  if (argc < 2 || strcmp(argv[1], "children")) {
    defaults();
    aborts();
  }
  if (argc < 2 || strcmp(argv[1], "defaults"))
    children();
  printf("done\n");
  return 0;
}
