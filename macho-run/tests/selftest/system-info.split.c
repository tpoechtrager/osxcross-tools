/* What a program learns about the machine and the system: host and Mach calls, sysctl, clocks, logs, versions. */
//--- mach-host.c
// mach_host_self, host_page_size and host_statistics64 (HOST_VM_INFO64), as the tools of OSXCross use them.
#include <mach/mach.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
int main(void) {
  host_t host = mach_host_self();
  vm_size_t page = 0;
  if (host == 0 || host == mach_task_self()) return 1;
  if (host_page_size(host, &page) != KERN_SUCCESS) return 2;
#if defined(__arm64__) || defined(__ARM64_ARCH_8_32__)
  if (page != 16384) return 3;
#else
  if (page != 4096) return 3;
#endif
  if ((int)page != getpagesize()) return 4;
  vm_statistics64_data_t info;
  memset(&info, 0xff, sizeof(info));
  mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
  if (host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&info, &count) != KERN_SUCCESS) return 5;
  if (count != HOST_VM_INFO64_COUNT) return 6;
  if (info.free_count == 0 || info.free_count == 0xffffffffu) return 7;
  if (info.purgeable_count != 0 || info.speculative_count != 0) return 8;   // not known: zeroed
  // free memory in bytes is plausible: more than 1 MiB
  if ((unsigned long long)info.free_count * page < (1ull << 20)) return 9;
  // another flavor, and a count that is too small
  count = HOST_VM_INFO64_COUNT;
  if (host_statistics64(host, 12345, (host_info64_t)&info, &count) != KERN_INVALID_ARGUMENT) return 10;
  count = 2;
  if (host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&info, &count) != KERN_FAILURE) return 11;
  puts("mach-host: ok");
  return 0;
}
//--- host-cpu-type.c
// host_info(HOST_BASIC_INFO) reports the CPU type of the slice that runs, as Apple's tools (otool, nm, size, lipo) use it
// to choose the slice of a universal file. Except on x86_64, the program's own mach header holds the same type: an Intel
// Mac reports CPU_TYPE_X86 with the subtype of x86_64h (checked on macOS 26).
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <mach/mach.h>
#include <stdio.h>
#include <string.h>
int main(void) {
  host_basic_info_data_t info;
  mach_msg_type_number_t count = HOST_BASIC_INFO_COUNT;
  memset(&info, 0xff, sizeof(info));
  if (host_info(mach_host_self(), HOST_BASIC_INFO, (host_info_t)&info, &count) != KERN_SUCCESS) return 1;
  const struct mach_header* mh = _dyld_get_image_header(0);  // 0 for a program that is linked statically
#if defined(__x86_64__)
  if (info.cpu_type != CPU_TYPE_X86 || info.cpu_subtype != 8) return 5;
#else
  if (mh && info.cpu_type != mh->cputype) return 3;
  if (mh && info.cpu_subtype != (mh->cpusubtype & ~CPU_SUBTYPE_MASK)) return 4;
#endif
#if defined(__arm64__)
  if (info.cpu_type != CPU_TYPE_ARM64) return 5;
#elif defined(__ARM64_ARCH_8_32__)
  if (info.cpu_type != CPU_TYPE_ARM64_32) return 5;
#elif defined(__arm__)
  if (info.cpu_type != CPU_TYPE_ARM) return 5;
#endif
  if (info.avail_cpus < 1) return 6;
  puts("host-cpu-type: ok");
  return 0;
}
//--- sysctl-values.c
/* Names of sysctl that programs ask for limits and the kind of machine: the size of the value and whether it is above 0.
   The .expected file is the output on macOS 27. */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/sysctl.h>

int main(void) {
  static const char* const names[] = {"kern.maxfilesperproc", "kern.maxprocperuid", "kern.ipc.somaxconn", "kern.safeboot",
                                      "kern.hv_vmm_present", "hw.memsize_usable", "vm.pagesize"};

  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    long long value = 0;
    size_t size = sizeof value;

    if (sysctlbyname(names[i], &value, &size, NULL, 0))
      printf("%s: %s\n", names[i], strerror(errno));
    else
      printf("%s: size %d, set %d\n", names[i], (int)size, value > 0);
  }

  return 0;
}
//--- sysctl-values.expected
kern.maxfilesperproc: size 4, set 1
kern.maxprocperuid: size 4, set 1
kern.ipc.somaxconn: size 4, set 1
kern.safeboot: size 4, set 0
kern.hv_vmm_present: size 4, set 0
hw.memsize_usable: size 8, set 1
vm.pagesize: size 4, set 1
//--- cpu-time.c
/* The CPU time of a busy loop shows in times(), getrusage(), clock() and the CPU time clocks. The output is that of macOS 26. */
#include <mach/mach.h>
#include <stdio.h>
#include <sys/resource.h>
#include <sys/times.h>
#include <time.h>

static volatile unsigned sink;

static double wall(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

static void burn(double seconds) {
  double end = wall() + seconds;
  while (wall() < end)
    for (int i = 0; i < 1000000; i++)
      sink += i;
}

static double user_time(int who) {
  struct rusage u;
  getrusage(who, &u);
  return u.ru_utime.tv_sec + u.ru_utime.tv_usec / 1e6;
}

static double cpu(clockid_t id) {
  struct timespec t;
  clock_gettime(id, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

int main(void) {
  struct tms a, b;
  double u = user_time(RUSAGE_SELF), p = cpu(CLOCK_PROCESS_CPUTIME_ID), th = cpu(CLOCK_THREAD_CPUTIME_ID);
  clock_t c = clock();
  times(&a);
  burn(1.0);
  times(&b);
  printf("times: %d\n", b.tms_utime - a.tms_utime >= 20);
  printf("getrusage: %d\n", user_time(RUSAGE_SELF) - u >= 0.2);
  printf("clock: %d\n", (double)(clock() - c) / CLOCKS_PER_SEC >= 0.2);
  printf("process clock: %d\n", cpu(CLOCK_PROCESS_CPUTIME_ID) - p >= 0.2);
  printf("thread clock: %d\n", cpu(CLOCK_THREAD_CPUTIME_ID) - th >= 0.2);
  return 0;
}
//--- cpu-time.expected
times: 1
getrusage: 1
clock: 1
process clock: 1
thread clock: 1
//--- mach-wait.c
/* mach_wait_until() sleeps until the deadline of mach_absolute_time(). The output is that of macOS 26. */
#include <mach/mach_time.h>
#include <stdint.h>
#include <stdio.h>

int main(void) {
  mach_timebase_info_data_t tb;
  mach_timebase_info(&tb);
  uint64_t tick_100ms = 100000000ull * tb.denom / tb.numer;
  uint64_t start = mach_absolute_time();
  int r = mach_wait_until(start + tick_100ms);
  uint64_t end = mach_absolute_time();
  printf("future: %d, reached %d, late by less than 10 s %d\n", r, end >= start + tick_100ms,
         end < start + 100 * tick_100ms);
  printf("past: %d\n", mach_wait_until(start));
  return 0;
}
//--- mach-wait.expected
future: 0, reached 1, late by less than 10 s 1
past: 0
//--- mach-exc-guard.c
/* task_get_exc_guard_behavior and task_set_exc_guard_behavior (AddressSanitizer turns the guard exceptions off with the
   second at startup). The expected output is that of macOS 26: the value starts at 0 and keeps what was set, another
   task is MACH_SEND_INVALID_DEST. Declared here: older SDKs lack them. */
#include <mach/mach.h>
#include <stdio.h>

kern_return_t task_get_exc_guard_behavior(mach_port_t task, uint32_t* behavior);
kern_return_t task_set_exc_guard_behavior(mach_port_t task, uint32_t behavior);

int main(void) {
  uint32_t b = 12345;

  printf("get %d 0x%x\n", task_get_exc_guard_behavior(mach_task_self(), &b), b);
  printf("set %d\n", task_set_exc_guard_behavior(mach_task_self(), 0x3c));
  b = 12345;
  printf("get %d 0x%x\n", task_get_exc_guard_behavior(mach_task_self(), &b), b);
  printf("set %d\n", task_set_exc_guard_behavior(mach_task_self(), 0));
  printf("get %d 0x%x\n", task_get_exc_guard_behavior(mach_task_self(), &b), b);
  printf("set other task %d\n", task_set_exc_guard_behavior(12345, 0));
  printf("get other task %d\n", task_get_exc_guard_behavior(12345, &b));
  return 0;
}
//--- mach-exc-guard.expected
get 0 0x0
set 0
get 0 0x3c
set 0
get 0 0x0
set other task 268435459
get other task 268435459
//--- char-rdev.c
// st_rdev of the character devices that have a fixed number on Darwin. The expected output, char-rdev.expected, is from
// macOS 26.
#include <stdio.h>
#include <sys/stat.h>

int main(void)
{
  const char* names[] = {"/dev/null", "/dev/zero", "/dev/random", "/dev/urandom", "/dev/tty", 0};
  struct stat random;

  // A macOS host passes its own numbers on, and macOS 27 has 17 for the random devices.
  if (stat("/dev/random", &random) == 0 && ((random.st_rdev >> 24) & 0xff) == 17) {
    puts("limit: the host's /dev/random has major number 17");
    return 0;
  }

  for (int i = 0; names[i]; i++) {
    struct stat st;

    if (stat(names[i], &st) != 0) {
      printf("%s: no\n", names[i]);
      continue;
    }

    printf("%s: %s major %d minor %d\n", names[i], S_ISCHR(st.st_mode) ? "char" : "not char", (int)(st.st_rdev >> 24) & 0xff,
           (int)(st.st_rdev & 0xffffff));
  }

  return 0;
}
//--- char-rdev.expected
/dev/null: char major 3 minor 2
/dev/zero: char major 3 minor 3
/dev/random: char major 14 minor 0
/dev/urandom: char major 14 minor 1
/dev/tty: char major 2 minor 0
//--- os-log.c
// os_log, asl_log and os_trace, as the sanitizer runtimes call them for a report: the messages go to the system log
// of macOS, not to stdout or stderr. The expected output, os-log.expected, is from macOS 26 (x86_64); the selftest
// also checks that stderr stays empty.
#include <asl.h>
#include <os/log.h>
#include <os/trace.h>
#include <stdio.h>

#pragma clang diagnostic ignored "-Wdeprecated-declarations"

int main(void) {
  os_log_t log = os_log_create("org.example.test", "selftest");

  printf("default log %d, created log %d\n", OS_LOG_DEFAULT != 0, log != 0);
  printf("enabled: default %d info %d debug %d error %d fault %d\n", os_log_type_enabled(OS_LOG_DEFAULT, OS_LOG_TYPE_DEFAULT),
         os_log_type_enabled(OS_LOG_DEFAULT, OS_LOG_TYPE_INFO), os_log_type_enabled(OS_LOG_DEFAULT, OS_LOG_TYPE_DEBUG),
         os_log_type_enabled(OS_LOG_DEFAULT, OS_LOG_TYPE_ERROR), os_log_type_enabled(OS_LOG_DEFAULT, OS_LOG_TYPE_FAULT));
  printf("os_trace enabled: info %d debug %d\n", os_trace_info_enabled(), os_trace_debug_enabled()); // macOS 27.3
  fflush(stdout);
  os_log(OS_LOG_DEFAULT, "default %d", 1);
  os_log_info(log, "info %s", "x");
  os_log_debug(log, "debug");
  os_log_error(OS_LOG_DEFAULT, "%{public}s", "error line");
  os_log_fault(log, "fault %p", (void*)log);
  os_trace("trace %d", 2); // _os_trace_with_buffer
  int info = 0, debug = 0;
  os_trace_info("trace %d", info = 1);
  os_trace_debug("trace %d", debug = 1);
  printf("os_trace evaluates arguments: info %d debug %d\n", info, debug);
  printf("asl_log %d\n", asl_log(NULL, NULL, ASL_LEVEL_ERR, "%s", "asl line"));
  return 0;
}
//--- os-log.expected
default log 1, created log 1
enabled: default 1 info 1 debug 0 error 1 fault 1
os_trace enabled: info 1 debug 0
os_trace evaluates arguments: info 1 debug 0
asl_log 0
//--- system-version-rt.c
/* __isOSVersionAtLeast of compiler-rt (lib/builtins/os_version_check.c), which objects of older compilers call: it reads
   SystemVersion.plist with CoreFoundation. The arguments are the version that the program sees. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

extern int32_t __isOSVersionAtLeast(int32_t major, int32_t minor, int32_t subminor);

int main(int argc, char** argv) {
  if (argc != 4)
    return 2;
  int major = atoi(argv[1]), minor = atoi(argv[2]), patch = atoi(argv[3]);
  int ok = __isOSVersionAtLeast(major, minor, patch) && __isOSVersionAtLeast(major - 1, 99, 0) &&
           !__isOSVersionAtLeast(major, minor, patch + 1) && !__isOSVersionAtLeast(major + 1, 0, 0);

  printf("system-version-rt: %s\n", ok ? "ok" : "wrong version");
  return !ok;
}
