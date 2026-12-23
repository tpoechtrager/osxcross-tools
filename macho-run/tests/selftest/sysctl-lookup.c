/* The lookup of a sysctl name or MIB is cheap, also for a name that does not exist. libunwind asks for
   hw.optional.arm.FEAT_SME every time it sets up the registers of a frame for an exception, so a slow lookup makes a
   program that throws in several threads many times slower. The loop runs in an instruction limit of the table
   (--max-insns): 20000 lookups of each kind must fit. The names and MIBs also have to resolve as before. */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/sysctl.h>

static int fails;

#define CHECK(cond)                                            \
  do {                                                         \
    if (!(cond)) {                                             \
      printf("sysctl-lookup: line %d: %s\n", __LINE__, #cond); \
      fails++;                                                 \
    }                                                          \
  } while (0)

static int mib_of(const char* name, int* mib) {
  size_t n = 4;

  return sysctlnametomib(name, mib, &n) ? -1 : (int)n;
}

/* NAME has no entry: sysctlbyname and sysctlnametomib fail with ENOENT. */
static void absent(const char* name) {
  int v, mib[4];
  size_t len = sizeof v;

  errno = 0;
  CHECK(sysctlbyname(name, &v, &len, NULL, 0) == -1 && errno == ENOENT);
  errno = 0;
  CHECK(mib_of(name, mib) == -1 && errno == ENOENT);
}

int main(void) {
  int mib[4], mib2[4], n, v, i, bad = 0;
  size_t len;

  /* The first entry of each kind, the last fixed one and a perflevel field round-trip through their MIB. */
  static const char* const names[] = {"hw.ncpu", "vm.swapusage", "hw.optional.floatingpoint", "hw.perflevel0.name"};
  for (i = 0; i < (int)(sizeof names / sizeof names[0]); i++) {
    n = mib_of(names[i], mib);
    CHECK(n >= 2);
    if (n >= 2) {
      len = 0;
      CHECK(sysctl(mib, (unsigned)n, NULL, &len, NULL, 0) == 0 && len > 0);
    }
  }

  n = mib_of("hw.optional.floatingpoint", mib);
  len = sizeof v;
  v = 0;
  CHECK(n == 2 && sysctl(mib, 2, &v, &len, NULL, 0) == 0 && v == 1);
  CHECK(mib_of("hw.ncpu", mib2) == 2 && mib2[0] == CTL_HW && mib2[1] == HW_NCPU);
  CHECK(mib_of("hw.perflevel0.l2cachesize", mib) == 2 && mib_of("hw.perflevel1.l2cachesize", mib2) == 2 &&
        mib[1] != mib2[1]);

  absent("hw.optional.no_such_feature");
  absent("hw.optional.");
  absent("hw.perflevel0.");
  absent("hw.perflevel00.name");
  absent("hw.perflevel99999999999.name");
  absent("hw.perflevel0.name.x");
  absent("hw.ncpux");
  absent("");

  /* An unknown MIB of every range of numbers that the runtime gives out itself. */
  int unknown[][2] = {{CTL_HW, 0x2000 + 1000}, {CTL_HW, 0x2800 + 15}, {CTL_HW, 0x3000 + 1000}, {CTL_KERN, 0x3000}};
  for (i = 0; i < (int)(sizeof unknown / sizeof unknown[0]); i++) {
    len = sizeof v;
    errno = 0;
    CHECK(sysctl(unknown[i], 2, &v, &len, NULL, 0) == -1 && errno == ENOENT);
  }

  /* The loop that the instruction limit is for. */
  n = mib_of("vm.swapusage", mib);
  for (i = 0; i < 20000; i++) {
    len = sizeof v;
    if (sysctlbyname("hw.optional.arm.FEAT_SME_no_such_name", &v, &len, NULL, 0) != -1)
      bad++;
    if (mib_of("hw.optional.floatingpoint", mib2) != 2)
      bad++;
    if (sysctl(unknown[2], 2, &v, &len, NULL, 0) != -1)
      bad++;
  }
  CHECK(n >= 2 && bad == 0);

  if (!fails)
    printf("sysctl-lookup: ok\n");
  return fails;
}
