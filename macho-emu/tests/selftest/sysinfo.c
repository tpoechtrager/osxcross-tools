/* sysctl, sysctlbyname, sysctlnametomib, uname and the host queries of Mach. The environment of the run says what
   the host has: CPUS (the CPUs that the program may use), MEMKB (MemTotal of /proc/meminfo), HOST (the host name),
   NATIVE=1 (the host CPU runs the program: its features are those of /proc/cpuinfo). */
#include <TargetConditionals.h>
#include <errno.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <sys/proc.h>
#include <sys/sysctl.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

static int fails;

#define CHECK(cond)                                      \
  do {                                                   \
    if (!(cond)) {                                       \
      printf("sysinfo: line %d: %s\n", __LINE__, #cond); \
      fails++;                                           \
    }                                                    \
  } while (0)

static long long quad(const char* name) {
  long long v = -1;
  size_t len = sizeof v;

  if (sysctlbyname(name, &v, &len, 0, 0) || len != sizeof v) {
    printf("sysinfo: %s as a quad: errno %d, length %zu\n", name, errno, len);
    fails++;
  }

  return v;
}

static int integer(const char* name) {
  int v = -1;
  size_t len = sizeof v;

  if (sysctlbyname(name, &v, &len, 0, 0) || len != sizeof v) {
    printf("sysinfo: %s as an int: errno %d, length %zu\n", name, errno, len);
    fails++;
  }

  return v;
}

static const char* string(const char* name, char* buf, size_t size) {
  size_t len = size;

  buf[0] = 0;

  if (sysctlbyname(name, buf, &len, 0, 0) || len != strlen(buf) + 1) {
    printf("sysinfo: %s as a string: errno %d, length %zu\n", name, errno, len);
    fails++;
  }

  return buf;
}

static int exists(const char* name) {
  size_t len = 0;

  return sysctlbyname(name, 0, &len, 0, 0) == 0;
}

/* Whether the host's /proc/cpuinfo lists FLAG among its flags or features. */
static int host_has(const char* flag) {
  FILE* f = fopen("/proc/cpuinfo", "r");
  char line[4096];
  size_t n = strlen(flag);
  int found = 0;

  if (!f)
    return -1;

  while (!found && fgets(line, sizeof line, f)) {
    char* p;

    if (strncmp(line, "flags", 5) && strncmp(line, "Features", 8))
      continue;

    for (p = strchr(line, ':'); p && (p = strstr(p, flag)); p++) {
      if ((p[-1] == ' ' || p[-1] == ':' || p[-1] == '\t') && (p[n] == ' ' || p[n] == '\n' || p[n] == 0)) {
        found = 1;
        break;
      }
    }
  }

  fclose(f);
  return found;
}

#if defined(__arm64__) || defined(__aarch64__) || defined(__ARM64_ARCH_8_32__)
#define ARM64 1
#endif

int main(void) {
  char s[256], t[256];
  const char* cpus_env = getenv("CPUS");
  int cpus = cpus_env ? atoi(cpus_env) : 1;
  struct utsname u;
  long long page, mem;
  int mib[4], v;
  size_t len, mlen;

  /* CPUs */
  CHECK(integer("hw.ncpu") == cpus);
  CHECK(integer("hw.activecpu") == cpus);
  CHECK(integer("hw.logicalcpu") == cpus);
  CHECK(integer("hw.logicalcpu_max") == cpus);
  CHECK(integer("hw.physicalcpu") >= 1 && integer("hw.physicalcpu") <= cpus);
  CHECK(integer("hw.physicalcpu_max") == integer("hw.physicalcpu"));
  CHECK(integer("hw.packages") >= 1);
  CHECK(integer("machdep.cpu.thread_count") == cpus);
  CHECK(integer("machdep.cpu.core_count") == integer("hw.physicalcpu"));

  /* memory: hw.memsize is a quad that an int does not hold, hw.pagesize is read both ways */
  mem = quad("hw.memsize");
  if (getenv("MEMKB"))
    CHECK(mem == atoll(getenv("MEMKB")) * 1024);
  v = 0;
  len = sizeof v;
  CHECK(sysctlbyname("hw.memsize", &v, &len, 0, 0) == -1 && errno == ENOMEM && len == 8);
  page = quad("hw.pagesize");
#if defined(ARM64)
  CHECK(page == 16384);
#else
  CHECK(page == 4096);
#endif
  CHECK(page == getpagesize());
  CHECK(integer("hw.pagesize") == page); /* an int-sized buffer gets the value too */
  CHECK(integer("hw.pagesize32") == page);
  CHECK(integer("hw.physmem") > 0);
  CHECK(quad("hw.cachelinesize") >= 16 && quad("hw.cachelinesize") <= 256);
  CHECK((quad("hw.cachelinesize") & (quad("hw.cachelinesize") - 1)) == 0);
  CHECK(quad("hw.l1dcachesize") >= 0 && quad("hw.l2cachesize") >= 0);
  if (exists("hw.cpufrequency"))
    CHECK(quad("hw.cpufrequency") > 100000000LL);
#if defined(ARM64)
  CHECK(!exists("hw.cpufrequency")); /* Apple silicon has none */
#endif
  CHECK(integer("hw.byteorder") == 1234);

  /* the machine */
  uname(&u);
  CHECK(!strcmp(u.sysname, "Darwin"));
  CHECK(!strcmp(string("hw.machine", s, sizeof s), u.machine));
  CHECK(string("hw.model", s, sizeof s)[0] != 0);
  CHECK(!strcmp(string("kern.ostype", s, sizeof s), "Darwin"));
  CHECK(!strcmp(string("kern.osrelease", s, sizeof s), u.release));
  CHECK(strchr(u.release, '.') && atoi(u.release) >= 10);
  snprintf(t, sizeof t, "Darwin Kernel Version %s:", u.release);
  CHECK(!strncmp(string("kern.version", s, sizeof s), t, strlen(t)));
  CHECK(!strcmp(s, u.version));
  CHECK(string("kern.osversion", s, sizeof s)[0] != 0);
  CHECK(string("kern.osproductversion", s, sizeof s)[0] >= '1' && strchr(s, '.'));
  /* the Darwin release belongs to the OS release: iOS 18 and macOS 15 are Darwin 24, from 26 on the OS number minus one */
  if (atoi(s) >= 26)
    CHECK(atoi(u.release) == atoi(s) - 1);
#if TARGET_OS_OSX && !TARGET_OS_MACCATALYST
  /* the values of the reference Mac, macOS 26.0 (sysctl kern.* and sw_vers there) */
  CHECK(!strcmp(s, "26.0"));
  CHECK(!strcmp(u.release, "25.0.0"));
  CHECK(!strcmp(string("kern.osversion", s, sizeof s), "25A5279m"));
  CHECK(!strncmp(u.version, "Darwin Kernel Version 25.0.0: Fri May 30 19:24:43 PDT 2025; root:xnu-12377.0.81.0.3~308/RELEASE_",
                 strlen("Darwin Kernel Version 25.0.0: Fri May 30 19:24:43 PDT 2025; root:xnu-12377.0.81.0.3~308/RELEASE_")));
#endif
#if defined(__x86_64__)
  CHECK(!strcmp(u.machine, "x86_64") && integer("hw.cputype") == 0x01000007 && integer("hw.cpusubtype") == 3);
#elif defined(__ARM64_ARCH_8_32__)
  CHECK(!strcmp(u.machine, "arm64_32") && integer("hw.cputype") == 0x0200000c);
#elif defined(__arm64__)
  CHECK(!strcmp(u.machine, "arm64") && integer("hw.cputype") == 0x0100000c);
#else
  CHECK(integer("hw.cputype") == 12);
#endif
  CHECK(integer("hw.cpu64bit_capable") == (sizeof(long) == 8));
  CHECK(!strcmp(string("kern.hostname", s, sizeof s), u.nodename));
  gethostname(t, sizeof t);
  CHECK(!strcmp(s, t));
  if (getenv("HOST"))
    CHECK(!strcmp(s, getenv("HOST")));
  CHECK(integer("kern.maxproc") > 0 && integer("kern.maxfiles") > 0);
  CHECK(integer("kern.argmax") >= 131072);
  CHECK(integer("kern.osrevision") == 199506);

  /* kern.boottime: a struct timeval before now */
  {
    struct timeval tv;

    len = sizeof tv;
    CHECK(sysctlbyname("kern.boottime", &tv, &len, 0, 0) == 0 && len == sizeof tv);
    CHECK(tv.tv_sec > 1000000000 && tv.tv_sec <= time(0));
  }

  /* string and size queries, a buffer that is too short */
  len = 0;
  CHECK(sysctlbyname("kern.ostype", 0, &len, 0, 0) == 0 && len == 7);
  len = 3;
  memset(s, 0, sizeof s);
  CHECK(sysctlbyname("kern.ostype", s, &len, 0, 0) == -1 && errno == ENOMEM && len == 7 && !strncmp(s, "Dar", 3));
  CHECK(sysctlbyname("hw.no_such_name", &v, &len, 0, 0) == -1 && errno == ENOENT);
  CHECK(sysctlbyname("hw.ncpu", 0, 0, &v, sizeof v) == -1 && errno == EPERM);

  /* names and MIBs */
  mlen = 4;
  CHECK(sysctlnametomib("hw.ncpu", mib, &mlen) == 0 && mlen == 2 && mib[0] == CTL_HW && mib[1] == HW_NCPU);
  mlen = 4;
  CHECK(sysctlnametomib("kern.ostype", mib, &mlen) == 0 && mlen == 2 && mib[0] == CTL_KERN && mib[1] == KERN_OSTYPE);
  mlen = 1;
  CHECK(sysctlnametomib("hw.ncpu", mib, &mlen) == -1 && errno == ENOMEM);
  mlen = 4;
  CHECK(sysctlnametomib("hw.nonsense", mib, &mlen) == -1 && errno == ENOENT);
  {
    static const char* const names[] = {"hw.memsize", "hw.activecpu", "kern.osproductversion", "kern.hostname",
                                        "hw.optional.floatingpoint", "machdep.cpu.brand_string", "hw.perflevel0.name"};

    for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++) {
      char a[256] = "", b[256] = "";
      size_t la = sizeof a, lb = sizeof b;

      mlen = 4;
      if (sysctlnametomib(names[i], mib, &mlen) || sysctl(mib, (u_int)mlen, a, &la, 0, 0) ||
          sysctlbyname(names[i], b, &lb, 0, 0) || la != lb || memcmp(a, b, la)) {
        printf("sysinfo: name and MIB of %s differ (errno %d)\n", names[i], errno);
        fails++;
      }
    }
  }
  /* sysctl(CTL_SYSCTL, 3, ...) turns a name into a MIB, too */
  {
    int name2oid[2] = {0, 3};
    int m[8];

    len = sizeof m;
    CHECK(sysctl(name2oid, 2, m, &len, (void*)"hw.ncpu", 7) == 0 && len == 2 * sizeof(int) && m[0] == CTL_HW &&
          m[1] == HW_NCPU);
  }

  /* kern.proc.pid.<pid> */
  {
    struct kinfo_proc k;
    const char* argv0 = "sysinfo";
    mib[0] = CTL_KERN;
    mib[1] = KERN_PROC;
    mib[2] = KERN_PROC_PID;
    mib[3] = getpid();
    len = 0;
    CHECK(sysctl(mib, 4, 0, &len, 0, 0) == 0 && len == sizeof k);
    len = sizeof k;
    memset(&k, 0xff, sizeof k);
    CHECK(sysctl(mib, 4, &k, &len, 0, 0) == 0 && len == sizeof k);
    CHECK(k.kp_proc.p_pid == getpid());
    CHECK(k.kp_eproc.e_ppid == getppid());
    CHECK(!(k.kp_proc.p_flag & P_TRACED));
    CHECK(!strncmp(k.kp_proc.p_comm, argv0, strlen(argv0)));
    CHECK(k.kp_proc.p_starttime.tv_sec > 1000000000);
    mib[3] = 0x7ffffff0;
    len = sizeof k;
    CHECK(sysctl(mib, 4, &k, &len, 0, 0) == 0 && len == 0);
    mib[3] = getppid();
    len = sizeof k;
    CHECK(sysctl(mib, 4, &k, &len, 0, 0) == 0 && len == sizeof k && k.kp_proc.p_pid == getppid());
  }

  /* CPU brand and features */
  CHECK(string("machdep.cpu.brand_string", s, sizeof s)[0] != 0);
#if defined(__x86_64__)
  {
    char f[256], f7[256];

    string("machdep.cpu.features", f, sizeof f);
    string("machdep.cpu.leaf7_features", f7, sizeof f7);
    CHECK(strstr(f, "FPU") && strstr(f, "SSE2") && strstr(f, "SSE4.2"));
    CHECK(integer("hw.optional.sse2") == 1 && integer("hw.optional.x86_64") == 1);
    CHECK(integer("hw.optional.avx2_0") == (strstr(f7, "AVX2") != 0));
    CHECK(integer("hw.optional.avx1_0") == (strstr(f, "AVX1.0") != 0));
    CHECK(strlen(string("machdep.cpu.vendor", s, sizeof s)) == 12);
    CHECK(integer("machdep.cpu.family") > 0 && integer("machdep.cpu.model") > 0);
    if (getenv("NATIVE")) {
      CHECK(integer("hw.optional.sse4_2") == host_has("sse4_2"));
      CHECK(integer("hw.optional.avx2_0") == host_has("avx2"));
      CHECK(integer("hw.optional.aes") == host_has("aes"));
    }
  }
#elif defined(ARM64)
  CHECK(integer("hw.optional.floatingpoint") == 1 && integer("hw.optional.neon") == 1);
  CHECK(integer("hw.optional.AdvSIMD") == 1);
  CHECK(exists("hw.optional.arm.FEAT_AES") && exists("hw.optional.arm.FEAT_LSE"));
  if (getenv("NATIVE")) {
    CHECK(integer("hw.optional.arm.FEAT_AES") == host_has("aes"));
    CHECK(integer("hw.optional.arm.FEAT_PMULL") == host_has("pmull"));
    CHECK(integer("hw.optional.arm.FEAT_SHA256") == host_has("sha2"));
    CHECK(integer("hw.optional.arm.FEAT_CRC32") == host_has("crc32"));
    CHECK(integer("hw.optional.arm.FEAT_LSE") == host_has("atomics"));
    CHECK(integer("hw.optional.arm.FEAT_FP16") == host_has("fphp"));
    CHECK(integer("hw.optional.arm.FEAT_DotProd") == host_has("asimddp"));
    CHECK(integer("hw.optional.armv8_2_sha512") == host_has("sha512"));
  } else {
    /* the CPU model of Unicorn */
    CHECK(integer("hw.optional.arm.FEAT_AES") == 1 && integer("hw.optional.arm.FEAT_CRC32") == 1);
    CHECK(integer("hw.optional.arm.FEAT_LSE") == 1);
  }
#else
  CHECK(integer("hw.optional.floatingpoint") == 1);
#endif

  /* performance levels: the CPUs of all levels are the CPUs of the program */
  {
    int n = integer("hw.nperflevels"), sum = 0;
    char name[64], lname[64];

    CHECK(n >= 1 && n <= 4);

    for (int i = 0; i < n; i++) {
      snprintf(name, sizeof name, "hw.perflevel%d.logicalcpu", i);
      sum += integer(name);
      snprintf(name, sizeof name, "hw.perflevel%d.physicalcpu", i);
      CHECK(integer(name) >= 1 && integer(name) <= cpus);
      snprintf(name, sizeof name, "hw.perflevel%d.name", i);
      CHECK(string(name, lname, sizeof lname)[0] != 0);
    }

    CHECK(sum == cpus);
    CHECK(!strcmp(string("hw.perflevel0.name", lname, sizeof lname), "Performance"));
    snprintf(name, sizeof name, "hw.perflevel%d.logicalcpu", n);
    CHECK(!exists(name));
  }

  /* vm.loadavg and vm.swapusage */
  {
    struct loadavg la;
    struct xsw_usage sw;

    len = sizeof la;
    CHECK(sysctlbyname("vm.loadavg", &la, &len, 0, 0) == 0 && len == sizeof la && la.fscale == 2048);
    CHECK(la.ldavg[0] < 2048 * 10000);
    double avg[4] = {-1, -1, -1, -1};
    CHECK(getloadavg(avg, 4) == 3 && avg[0] >= 0 && avg[0] < 10000 && avg[2] >= 0 && avg[3] == -1);
    CHECK(getloadavg(avg, 1) == 1);
    len = sizeof sw;
    CHECK(sysctlbyname("vm.swapusage", &sw, &len, 0, 0) == 0 && len == sizeof sw);
    CHECK(sw.xsu_used <= sw.xsu_total && sw.xsu_avail + sw.xsu_used == sw.xsu_total);
  }

  /* mach_timebase_info and hw.tbfrequency say the same */
  {
    mach_timebase_info_data_t tb;
    uint64_t a, b;

    mach_timebase_info(&tb);
#if defined(__aarch64__)
    CHECK(tb.numer == 125 && tb.denom == 3);
#else
    CHECK(tb.numer == 1 && tb.denom == 1);
#endif
    CHECK(quad("hw.tbfrequency") == 1000000000LL * tb.denom / tb.numer);
    a = mach_absolute_time();
    usleep(50000);
    b = mach_absolute_time();
    /* 50 ms in nanoseconds, with a generous upper bound */
    CHECK((b - a) * tb.numer / tb.denom >= 45000000ull && (b - a) * tb.numer / tb.denom < 2000000000ull);
  }

  if (!fails)
    puts("sysinfo: ok");
  return fails != 0;
}
