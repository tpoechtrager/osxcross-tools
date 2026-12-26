/* mkstemps, mkostemps, mkostemp, the set*id calls, getpriority, setpriority, getdtablesize, strtonum and basename_r,
   compared with macOS 26 run by a user without privileges (libc-posix-extra.expected). */
#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

/* Not declared by older SDKs (iPhoneOS 11.4). */
long long strtonum(const char*, long long, long long, const char**);

static void r(const char* what, long v)
{
  printf("%s: %ld errno %d\n", what, v, v == -1 ? errno : 0);
  errno = 0;
}

static void num(const char* s, long long min, long long max)
{
  const char* err = "unset";
  errno = 0;
  long long v = strtonum(s, min, max, &err);
  printf("strtonum \"%s\" %lld..%lld: %lld %s errno %d\n", s, min, max, v, err ? err : "null", errno);
}

int main(void)
{
  char t[64], b[1024];
  int fd;

  if (geteuid() == 0)
    {
      puts("runs as root: skipped");
      return 0;
    }
  strcpy(t, "/tmp/mrunXXXXXX.txt");
  fd = mkstemps(t, 4);
  printf("mkstemps: %s, length %zu, suffix %s, X left %d\n", fd >= 0 ? "ok" : "failed", strlen(t), t + strlen(t) - 4,
         strstr(t, "XXXXXX") != 0);
  close(fd);
  unlink(t);
  strcpy(t, "/tmp/mrunXXXXXX.txt");
  fd = mkstemps(t, 5);
  printf("mkstemps with the last X in the suffix: %s, X left %d\n", fd >= 0 ? "ok" : "failed", strstr(t, "X.txt") != 0);
  close(fd);
  unlink(t);
  strcpy(t, "/tmp/mrunXXXXXX");
  r("mkstemps suffix longer than the name", mkstemps(t, 40));
  fd = mkostemps(t, 0, O_CLOEXEC);
  printf("mkostemps O_CLOEXEC: close-on-exec %d\n", fd >= 0 ? fcntl(fd, F_GETFD) & FD_CLOEXEC : -1);
  close(fd);
  unlink(t);
  strcpy(t, "/tmp/mrunXXXXXX");
  r("mkostemps O_TRUNC", mkostemps(t, 0, O_TRUNC));
  strcpy(t, "/tmp/mrunXXXXXX");
  fd = mkostemp(t, O_APPEND);
  printf("mkostemp O_APPEND: append %d\n", fd >= 0 ? (fcntl(fd, F_GETFL) & O_APPEND) != 0 : -1);
  close(fd);
  unlink(t);

  uid_t u = getuid();
  gid_t g = getgid();
  r("setuid to the own id", setuid(u));
  r("setuid 0", setuid(0));
  r("seteuid to the own id", seteuid(u));
  r("seteuid 0", seteuid(0));
  r("setgid to the own id", setgid(g));
  r("setgid 0", setgid(0));
  r("setegid to the own id", setegid(g));
  r("setegid 0", setegid(0));
  r("setreuid -1 -1", setreuid(-1, -1));
  r("setreuid to the own id", setreuid(u, u));
  r("setreuid 0 0", setreuid(0, 0));
  r("setregid to the own id", setregid(g, g));
  r("setregid 0 0", setregid(0, 0));

  r("getpriority", getpriority(PRIO_PROCESS, 0));
  r("getpriority 7", getpriority(7, 0));
  r("getpriority of process 1", getpriority(PRIO_PROCESS, 1));
  r("getpriority of a process that does not exist", getpriority(PRIO_PROCESS, 999999));
  r("getpriority PRIO_PGRP", getpriority(PRIO_PGRP, 0));
  r("getpriority PRIO_USER", getpriority(PRIO_USER, 0));
  r("setpriority 5", setpriority(PRIO_PROCESS, 0, 5));
  r("  getpriority", getpriority(PRIO_PROCESS, 0));
  r("setpriority 3", setpriority(PRIO_PROCESS, getpid(), 3));
  r("  getpriority", getpriority(PRIO_PROCESS, 0));
  r("setpriority 30", setpriority(PRIO_PROCESS, 0, 30));
  r("  getpriority", getpriority(PRIO_PROCESS, 0));
  r("setpriority 7", setpriority(7, 0, 1));

  struct rlimit rl;
  getrlimit(RLIMIT_NOFILE, &rl);
  printf("getdtablesize is RLIMIT_NOFILE: %d\n", (rlim_t)getdtablesize() == rl.rlim_cur);

  num("42", 0, 100);
  num("420", 0, 100);
  num("-5", 0, 100);
  num("x", 0, 100);
  num("5", 10, 1);
  num(" 7", 0, 100);
  num("7 ", 0, 100);
  num("", 0, 100);
  num("99999999999999999999", 0, 100);
  num("-99999999999999999999", -100, 100);

  static const char* paths[] = {"/a/b/c.txt", "", "///", "/a/b//", "c", "/", "a/"};
  for (size_t i = 0; i < sizeof paths / sizeof paths[0]; i++)
    printf("basename_r \"%s\": %s\n", paths[i], basename_r(paths[i], b));
  return 0;
}
