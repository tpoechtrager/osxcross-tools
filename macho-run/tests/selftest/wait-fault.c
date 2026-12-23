/* A child that ends by a fault or an unhandled signal: waitpid and waitid of the parent report the signal with
   Darwin's numbers, for a child of fork and one of posix_spawn. The numbers are those of macOS 26. Run with "child" and a
   mode as arguments, the program is the child. macOS 26 never ends the children of "ignored" and "blocked" (they fault
   again and again); the emulator ends them. */
#include <signal.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

extern char** environ;

static volatile int* volatile nowhere;
static volatile int zero, hundred = 100;

__attribute__((noinline)) static void store(volatile int* p) {
  *p = 1;
}

static void leave(int sig) {
  signal(sig, SIG_DFL);
}

__attribute__((noinline)) static int recurse(int n) {
  volatile char frame[4096];

  frame[0] = (char)n;
  return n == 0 ? 0 : recurse(n + 1) + frame[0];
}

static int child(const char* mode) {
  struct rlimit core = {0, 0};

  setrlimit(RLIMIT_CORE, &core);

  if (!strcmp(mode, "null-read"))
    return *nowhere;
  if (!strcmp(mode, "null-write"))
    *nowhere = 1;
  if (!strcmp(mode, "null-call"))
    ((void (*)(void))(uintptr_t)nowhere)();
  if (!strcmp(mode, "read-only")) {
    volatile char* p = mmap(NULL, 1 << 16, PROT_READ, MAP_PRIVATE | MAP_ANON, -1, 0);

    p[0] = 1;
  }
  if (!strcmp(mode, "no-access")) {
    volatile char* p = mmap(NULL, 1 << 16, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);

    return p[0];
  }
  if (!strcmp(mode, "overflow"))
    return recurse(1);
  if (!strcmp(mode, "trap"))
    __builtin_trap();
  if (!strcmp(mode, "divide")) {
#if defined(__x86_64__) || defined(__i386__)
    return hundred / zero;
#else
    raise(SIGFPE);
#endif
  }
  if (!strcmp(mode, "abort"))
    abort();
  if (!strcmp(mode, "kill"))
    raise(SIGKILL);
  if (!strcmp(mode, "raise-segv"))
    raise(SIGSEGV);
  if (!strcmp(mode, "raise-bus"))
    kill(getpid(), SIGBUS);
  if (!strcmp(mode, "handler")) { /* the handler sets the default and returns: the fault happens again */
    signal(SIGSEGV, leave);
    signal(SIGBUS, leave);
    store(nowhere);
  }
  if (!strcmp(mode, "ignored")) {
    signal(SIGSEGV, SIG_IGN);
    *nowhere = 1;
  }
  if (!strcmp(mode, "blocked")) {
    sigset_t s;

    sigemptyset(&s);
    sigaddset(&s, SIGSEGV);
    sigprocmask(SIG_BLOCK, &s, NULL);
    *nowhere = 1;
  }
  if (!strcmp(mode, "exit-112")) /* a status that the loader uses for a fault of its own */
    return 112;
  return 3;
}

/* The udf of 32-bit ARM is an undefined instruction for the loader. */
#if defined(__x86_64__) || defined(__i386__) || defined(__arm__) && !defined(__LP64__) && !defined(__ARM64_ARCH_8_32__)
#define TRAP_SIGNAL SIGILL
#else
#define TRAP_SIGNAL SIGTRAP
#endif

static const struct {
  const char* mode;
  int sig, status;
} cases[] = {
    {"null-read", SIGSEGV, 0},  {"null-write", SIGSEGV, 0}, {"null-call", SIGSEGV, 0},
    {"read-only", SIGBUS, 0},   {"no-access", SIGBUS, 0},   {"overflow", SIGSEGV, 0},
    {"trap", TRAP_SIGNAL, 0},   {"divide", SIGFPE, 0},      {"abort", SIGABRT, 0},
    {"kill", SIGKILL, 0},       {"raise-segv", SIGSEGV, 0}, {"raise-bus", SIGBUS, 0},
    {"handler", SIGSEGV, 0},    {"ignored", SIGSEGV, 0},    {"blocked", SIGSEGV, 0},
    {"exit-112", 0, 112},       {"exit-3", 0, 3},
};

static int failures;

static void check(const char* how, const char* mode, const char* call, int got_sig, int got_status, int sig,
                  int status) {
  int ok = got_sig == sig && got_status == status;

  failures += !ok;
  if (!ok || getenv("SHOW"))
    printf("%s %s %s: signal %d status %d, expected signal %d status %d\n", how, mode, call, got_sig, got_status, sig,
           status);
}

int main(int argc, char** argv) {
  if (argc > 2 && !strcmp(argv[1], "child"))
    return child(argv[2]);

  for (int spawn = 0; spawn < 2; spawn++) {
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
      for (int id = 0; id < 2; id++) {
        const char *how = spawn ? "spawn" : "fork", *mode = cases[i].mode;
        pid_t pid = -1;

        fflush(stdout);

        if (spawn) {
          char* args[] = {argv[0], "child", (char*)mode, NULL};

          if (posix_spawn(&pid, argv[0], NULL, NULL, args, environ)) {
            perror("posix_spawn");
            return 2;
          }
        } else {
          pid = fork();
          if (pid == 0)
            _exit(child(mode));
        }

        if (id) {
          siginfo_t si;

          memset(&si, 0, sizeof si);
          if (waitid(P_PID, (id_t)pid, &si, WEXITED) || si.si_pid != pid) {
            perror("waitid");
            return 2;
          }

          int killed = si.si_code == CLD_KILLED || si.si_code == CLD_DUMPED;

          check(how, mode, "waitid", killed ? si.si_status : 0, killed ? 0 : si.si_status, cases[i].sig,
                cases[i].status);
        } else {
          int st = 0;

          if (waitpid(pid, &st, 0) != pid) {
            perror("waitpid");
            return 2;
          }

          check(how, mode, "waitpid", WIFSIGNALED(st) ? WTERMSIG(st) : 0, WIFEXITED(st) ? WEXITSTATUS(st) : 0,
                cases[i].sig, cases[i].status);
        }
      }
    }
  }

  printf("failures: %d\n", failures);
  return failures != 0;
}
