/* For tests/mode.sh, which runs one mode per call:
     cpus               the number of CPUs that the program sees: 1 under Unicorn
     env NAME...        NAME=VALUE or NAME unset, then how many variables start with MACHO_RUN_
     spawn PATH ARGS    posix_spawn PATH and wait for it; spawn-env: with only SPAWNED=1 as the environment
     fork PATH ARGS     fork, execv and wait
     exec PATH ARGS     execv in this process
     wait               reads from standard input
     brand              the first word of machdep.cpu.brand_string: "Unicorn", "dynarmic" or a CPU of the host
     segv, abort        a write through a null pointer, abort()
     sigill HOW         an illegal instruction: plain, handler (exits with 7), ignore or block
   The instruction is undefined on every CPU. Its encoding is that of an RDM (arm64) or a VEX (x86) instruction. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <sys/wait.h>
#include <TargetConditionals.h>
#include <unistd.h>
#if !TARGET_OS_WATCH
#include <spawn.h>
#endif

extern char **environ;

static void handler(int sig)
{
  (void)sig;
  write(1, "handled\n", 8);
  _exit(7);
}

static void illegal(void)
{
#if defined(__x86_64__) || defined(__i386__)
  __asm__ volatile(".byte 0xc5, 0xfc, 0xff, 0xc0");
#elif defined(__aarch64__)
  __asm__ volatile(".inst 0x2e008400");
#else
  __builtin_trap();
#endif
}

#if !TARGET_OS_WATCH
static int result(pid_t pid)
{
  int status;

  if (waitpid(pid, &status, 0) != pid)
    return 99;
  return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}
#endif

int main(int argc, char **argv)
{
  const char *what = argc > 1 ? argv[1] : "cpus";

  if (!strcmp(what, "cpus")) {
    printf("cpus=%ld\n", sysconf(_SC_NPROCESSORS_ONLN));
  } else if (!strcmp(what, "env")) {
    int mrun = 0;

    for (int i = 2; i < argc; i++) {
      const char *v = getenv(argv[i]);

      if (v)
        printf("%s=%s\n", argv[i], v);
      else
        printf("%s unset\n", argv[i]);
    }
    for (char **e = environ; *e; e++)
      mrun += !strncmp(*e, "MACHO_RUN_", 10);
    printf("mrun=%d\n", mrun);
  } else if (!strcmp(what, "brand")) {
    char brand[128] = "";
    size_t size = sizeof brand - 1;

    if (sysctlbyname("machdep.cpu.brand_string", brand, &size, 0, 0))
      return 96;
    printf("%s\n", strtok(brand, " "));
  } else if (!strcmp(what, "segv")) {
    *(volatile int *)8 = 0;
  } else if (!strcmp(what, "abort")) {
    abort();
  } else if (!strcmp(what, "wait")) {
    char c;

    return read(0, &c, 1) != 1;
  } else if (!strcmp(what, "sigill")) {
    const char *how = argc > 2 ? argv[2] : "plain";

    if (!strcmp(how, "handler"))
      signal(SIGILL, handler);
    if (!strcmp(how, "ignore"))
      signal(SIGILL, SIG_IGN);
    if (!strcmp(how, "block")) {
      sigset_t set;

      sigemptyset(&set);
      sigaddset(&set, SIGILL);
      sigprocmask(SIG_BLOCK, &set, 0);
    }
    illegal();
    return 1;
#if !TARGET_OS_WATCH
  } else if (argc > 2 && (!strcmp(what, "spawn") || !strcmp(what, "spawn-env"))) {
    static char *only[] = { "SPAWNED=1", 0 };
    pid_t pid;

    if (posix_spawn(&pid, argv[2], 0, 0, argv + 2, what[5] ? only : environ))
      return 98;
    return result(pid);
  } else if (argc > 2 && !strcmp(what, "fork")) {
    pid_t pid = fork();

    if (pid == 0) {
      execv(argv[2], argv + 2);
      _exit(98);
    }
    return pid < 0 ? 97 : result(pid);
  } else if (argc > 2 && !strcmp(what, "exec")) {
    execv(argv[2], argv + 2);
    return 98;
#endif
  } else {
    return 2;
  }
  return 0;
}
