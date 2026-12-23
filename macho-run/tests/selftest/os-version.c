/* The OS version that a program sees: kern.osproductversion, what follows from it, _availability_version_check (behind
   __builtin_available), and the same in a child process. The loader's MACHO_RUN_OS_VERSION sets the version of macOS
   programs; WANT_MAC is the version that they expect then (26.0 without it). */
#include <TargetConditionals.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(c)                                    \
  do {                                              \
    if (!(c)) {                                     \
      printf("os-version: line %d: %s\n", __LINE__, #c); \
      return 1;                                     \
    }                                               \
  } while (0)

typedef struct {
  uint32_t platform, version;
} build_version;
extern bool _availability_version_check(uint32_t count, build_version* versions);

static bool available(uint32_t platform, uint32_t version) {
  build_version v = {platform, version};

  return _availability_version_check(1, &v);
}

static void string(const char* name, char* buf, size_t size) {
  if (sysctlbyname(name, buf, &size, NULL, 0))
    strcpy(buf, "?");
}

int main(int argc, char** argv) {
  char product[32], release[32], build[32];
  struct utsname u;
  int major = 0, minor = 0, patch = 0;

  string("kern.osproductversion", product, sizeof product);
  string("kern.osrelease", release, sizeof release);
  string("kern.osversion", build, sizeof build);
  CHECK(sscanf(product, "%d.%d.%d", &major, &minor, &patch) >= 2);
  CHECK(!uname(&u) && !strcmp(u.release, release));

#if TARGET_OS_OSX && !TARGET_OS_MACCATALYST
  const char* want = getenv("WANT_MAC") ? getenv("WANT_MAC") : "26.0";
  const int darwin = major >= 26 ? major - 1 : major == 10 ? minor + 4 : major + 9;
  char expected[160];

  CHECK(!strcmp(product, want));
  snprintf(expected, sizeof expected, "%d.%d.0", darwin, major == 10 ? patch : minor);
  CHECK(!strcmp(release, expected));

  if (!strcmp(want, "26.0")) {
    CHECK(!strcmp(build, "25A5279m"));
    CHECK(strstr(u.version, ": Fri May 30 19:24:43 PDT 2025; root:xnu-12377.0.81.0.3~308/RELEASE_"));
  } else {
    snprintf(expected, sizeof expected, "%dA0", darwin);
    CHECK(!strcmp(build, expected));
    CHECK(strstr(u.version, ": macho-run; root:xnu/RELEASE_"));
  }
  snprintf(expected, sizeof expected, "Darwin Kernel Version %s:", release);
  CHECK(!strncmp(u.version, expected, strlen(expected)));
#endif

#if !TARGET_OS_MACCATALYST /* its availability checks have iOS versions */
#if TARGET_OS_OSX
  const uint32_t own = 1;
#elif TARGET_OS_WATCH
  const uint32_t own = 4;
#elif TARGET_OS_VISION
  const uint32_t own = 11;
#elif TARGET_OS_TV
  const uint32_t own = 3;
#else
  const uint32_t own = 2;
#endif
  const uint32_t current = (uint32_t)major << 16 | (uint32_t)minor << 8 | (uint32_t)patch;

  CHECK(available(own, current) && available(own, current - 1));
  CHECK(!available(own, current + 1) && !available(own, current + 0x10000));
  CHECK(available(own == 1 ? 2 : 1, 0x630000)); /* another platform, as on macOS */

  build_version first[2] = {{own, current + 1}, {own, current}};

  CHECK(!_availability_version_check(2, first));
#endif

  if (argc > 1 && !strcmp(argv[1], "child")) {
    puts("os-version ok");
    return 0;
  }

  /* A child with an environment of its own sees the same version. */
  char wanted[64];
  char* child_argv[] = {argv[0], (char*)"child", NULL};
  char* child_env[] = {NULL, NULL};
  pid_t pid;
  int status;

  if (getenv("WANT_MAC")) {
    snprintf(wanted, sizeof wanted, "WANT_MAC=%s", getenv("WANT_MAC"));
    child_env[0] = wanted;
  }
  fflush(stdout);
  CHECK(!posix_spawn(&pid, argv[0], NULL, NULL, child_argv, child_env));
  CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && !WEXITSTATUS(status));
  return 0;
}
