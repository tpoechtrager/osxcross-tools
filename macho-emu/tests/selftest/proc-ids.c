// User and group ids, process groups and sessions, and resource limits with Darwin's numbers. selftest.sh passes
// the values of the host (id, ulimit) in the environment. The exit code is the number of the first failed check.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

static int n;
#define CHECK(c)                                                                                   \
  do {                                                                                             \
    n++;                                                                                           \
    if (!(c)) {                                                                                    \
      fprintf(stderr, "proc-ids: check %d failed (line %d)\n", n, __LINE__);                       \
      return n;                                                                                    \
    }                                                                                              \
  } while (0)

static unsigned long long env(const char* name) {
  const char* v = getenv(name);
  if (!v)
    return 12345;
  return strcmp(v, "unlimited") ? strtoull(v, 0, 10) : RLIM_INFINITY;
}

int main(void) {
  CHECK(getuid() == env("UID") && geteuid() == env("EUID"));
  CHECK(getgid() == env("GID") && getegid() == env("EGID"));

  // getgroups: the count, then the groups of `id -G` (separated by commas) in any order.
  gid_t g[64];
  int k = getgroups(0, 0);
  CHECK(k > 0 && k <= 64 && getgroups(64, g) == k);
  const char* list = getenv("GROUPS");
  CHECK(list != 0);
  int listed = 0;
  for (const char* s = list; *s;) {
    unsigned long v = strtoul(s, (char**)&s, 10);
    int found = 0;
    for (int i = 0; i < k; i++)
      found |= g[i] == v;
    CHECK(found);
    listed++;
    while (*s == ',')
      s++;
  }
  CHECK(listed == k || listed == k + 1 || listed + 1 == k); // id -G may list the primary group twice or not at all
  if (k > 1)
    CHECK(getgroups(1, g) == -1 && errno == EINVAL);

  // Process group and session.
  pid_t pg = getpgrp(), sid = getsid(0);
  CHECK(pg > 0 && getpgid(0) == pg && getpgid(getpid()) == pg && sid > 0);
  CHECK(getpgid(2147483000) == -1 && errno == ESRCH);
  CHECK(setpgid(0, 0) == 0 && getpgrp() == getpid());
  CHECK(setsid() == -1 && errno == EPERM); // a group leader cannot start a session

  // Limits: Darwin's resource numbers and RLIM_INFINITY; the main thread's stack is the loader's (4 MiB).
  struct rlimit rl;
  CHECK(RLIMIT_NOFILE == 8 && RLIMIT_AS == 5 && RLIM_INFINITY == 0x7fffffffffffffffULL);
  CHECK(getrlimit(RLIMIT_NOFILE, &rl) == 0 && rl.rlim_cur == env("NOFILE") && rl.rlim_max == env("NOFILE_MAX"));
  CHECK(getrlimit(RLIMIT_CPU, &rl) == 0 && rl.rlim_cur == env("CPU"));
  CHECK(getrlimit(RLIMIT_STACK, &rl) == 0 && (rl.rlim_cur == 4 << 20 || rl.rlim_cur == 8 << 20)); // 4 MiB in the emulator, 8 MiB on macOS
  CHECK(getrlimit(42, &rl) == -1 && errno == EINVAL);
  CHECK(getrlimit(RLIMIT_NOFILE, &rl) == 0);
  rl.rlim_cur = 200;
  CHECK(setrlimit(RLIMIT_NOFILE, &rl) == 0 && getrlimit(RLIMIT_NOFILE, &rl) == 0 && rl.rlim_cur == 200);
  rl.rlim_cur = rl.rlim_max + (rl.rlim_max != RLIM_INFINITY);
  CHECK(rl.rlim_max == RLIM_INFINITY || (setrlimit(RLIMIT_NOFILE, &rl) == -1 && errno == EINVAL));
  puts("proc-ids: ok");
  return 0;
}
