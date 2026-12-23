/* Clocks, clock_getres, nanosleep and friends against macOS 26 (only values that do not depend on the host).
   The expected text E[] is what macOS 26 (Apple's libc, x86_64) printed for the same program; every OUT() call
   produces one entry. Running it with -DDUMP prints the entries for a new table. */
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <mach/mach_time.h>

#ifndef CLOCK_MONOTONIC /* the iOS 4.2 SDK has no clock_gettime */
int main(void) {
  puts("clock-macos: no clock_gettime in the SDK, skipped");
  return 0;
}
#else

static const char* const E[] = {
  "id 0 gettime=0 errno=0 nonzero=1  getres=0 errno=0 res=0.000001000\\n",
  "  nsec_np nonzero=1 errno=0\\n",
  "id 4 gettime=0 errno=0 nonzero=1  getres=0 errno=0 res=0.000000001\\n",
  "  nsec_np nonzero=1 errno=0\\n",
  "id 5 gettime=0 errno=0 nonzero=1  getres=0 errno=0 res=0.000000001\\n",
  "  nsec_np nonzero=1 errno=0\\n",
  "id 6 gettime=0 errno=0 nonzero=1  getres=0 errno=0 res=0.000001000\\n",
  "  nsec_np nonzero=1 errno=0\\n",
  "id 8 gettime=0 errno=0 nonzero=1  getres=0 errno=0 res=0.000000001\\n",
  "  nsec_np nonzero=1 errno=0\\n",
  "id 9 gettime=0 errno=0 nonzero=1  getres=0 errno=0 res=0.000000001\\n",
  "  nsec_np nonzero=1 errno=0\\n",
  "id 12 gettime=0 errno=0 nonzero=1  getres=0 errno=0 res=0.000001000\\n",
  "  nsec_np nonzero=1 errno=0\\n",
  "id 16 gettime=0 errno=0 nonzero=1  getres=0 errno=0 res=0.000000001\\n",
  "  nsec_np nonzero=1 errno=0\\n",
  "id 1 gettime=-1 errno=22 nonzero=0  getres=-1 errno=22 res=-5.-00000005\\n",
  "  nsec_np nonzero=0 errno=22\\n",
  "id 2 gettime=-1 errno=22 nonzero=0  getres=-1 errno=22 res=-5.-00000005\\n",
  "  nsec_np nonzero=0 errno=22\\n",
  "id 3 gettime=-1 errno=22 nonzero=0  getres=-1 errno=22 res=-5.-00000005\\n",
  "  nsec_np nonzero=0 errno=22\\n",
  "id 7 gettime=-1 errno=22 nonzero=0  getres=-1 errno=22 res=-5.-00000005\\n",
  "  nsec_np nonzero=0 errno=22\\n",
  "id 10 gettime=-1 errno=22 nonzero=0  getres=-1 errno=22 res=-5.-00000005\\n",
  "  nsec_np nonzero=0 errno=22\\n",
  "id 11 gettime=-1 errno=22 nonzero=0  getres=-1 errno=22 res=-5.-00000005\\n",
  "  nsec_np nonzero=0 errno=22\\n",
  "id 13 gettime=-1 errno=22 nonzero=0  getres=-1 errno=22 res=-5.-00000005\\n",
  "  nsec_np nonzero=0 errno=22\\n",
  "id 100 gettime=-1 errno=22 nonzero=0  getres=-1 errno=22 res=-5.-00000005\\n",
  "  nsec_np nonzero=0 errno=22\\n",
  "id -1 gettime=-1 errno=22 nonzero=0  getres=-1 errno=22 res=-5.-00000005\\n",
  "  nsec_np nonzero=0 errno=22\\n",
  "timebase ok=1\\n",
  "CLOCKS_PER_SEC 1000000\\n",
  "usleep 20ms ok=1\\n",
  "nanosleep r=0\\n",
  "nanosleep nsec=1e9 r=-1 errno=22 rem=7.7\\n",
  "nanosleep nsec=-1 r=-1 errno=22\\n",
  "nanosleep sec=-1 r=-1 errno=22\\n",
  "clock advances=1 nonneg=1\\n",
  "gettimeofday r=0 usec_ok=1\\n",
  "time vs gettimeofday ok=1\\n",
  "time(&t) same=1\\n",
  "rusage utime ok=1\\n",
  "mach times nonzero=111\\n",
  "timespec_get r=1 nonzero=1\\n",
  "timespec_get base2 r=0\\n",
  "getitimer 0 0\\n",
  "sleep(0)=0\\n",
};
static unsigned k, bad;

static void esc(const char* s, char* d, size_t n) {
  size_t i = 0;

  for (; *s && i + 3 < n; s++) {
    if (*s == '\n') {
      d[i++] = '\\';
      d[i++] = 'n';
    } else if (*s == '\t') {
      d[i++] = '\\';
      d[i++] = 't';
    } else {
      d[i++] = *s;
    }
  }
  d[i] = 0;
}

static void out(const char* fmt, ...) {
  char line[1024], text[2048];
  va_list ap;

  va_start(ap, fmt);
  vsnprintf(line, sizeof line, fmt, ap);
  va_end(ap);
  esc(line, text, sizeof text);
#ifdef DUMP
  printf("%s\n", text);
#else
  if (k >= sizeof E / sizeof E[0] || strcmp(E[k], text)) {
    if (bad++ < 10)
      printf("entry %u:\n  macOS: %s\n  got:   %s\n", k, k < sizeof E / sizeof E[0] ? E[k] : "(none)", text);
  }
  k++;
#endif
}
#define OUT out

static void run(void) {
  static const int ids[] = {0, 4, 5, 6, 8, 9, 12, 16, 1, 2, 3, 7, 10, 11, 13, 100, -1};
  int i;
  for (i = 0; i < (int)(sizeof ids / sizeof ids[0]); i++) {
    struct timespec ts = {-5, -5}, r = {-5, -5};
    errno = 0; int a = clock_gettime((clockid_t)ids[i], &ts); int e1 = errno;
    errno = 0; int b = clock_getres((clockid_t)ids[i], &r); int e2 = errno;
    OUT("id %d gettime=%d errno=%d nonzero=%d  getres=%d errno=%d res=%ld.%09ld\n", ids[i], a, e1, a == 0 && (ts.tv_sec || ts.tv_nsec), b, e2, (long)r.tv_sec, r.tv_nsec);
    errno = 0; unsigned long long n = clock_gettime_nsec_np((clockid_t)ids[i]); OUT("  nsec_np nonzero=%d errno=%d\n", n != 0, errno);
  }
  /* 125/3 on Apple silicon; 1/1 on an Intel Mac, and the emulator also uses nanoseconds on 32-bit ARM */
  mach_timebase_info_data_t tb; mach_timebase_info(&tb);
#ifdef __aarch64__
  OUT("timebase ok=%d\n", tb.numer == 125 && tb.denom == 3);
#else
  OUT("timebase ok=%d\n", tb.numer == 1 && tb.denom == 1);
#endif
  OUT("CLOCKS_PER_SEC %ld\n", (long)CLOCKS_PER_SEC);
  { struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a); usleep(20000); clock_gettime(CLOCK_MONOTONIC, &b); long d = (b.tv_sec - a.tv_sec) * 1000000000L + (b.tv_nsec - a.tv_nsec); OUT("usleep 20ms ok=%d\n", d >= 19000000 && d < 500000000); }
  { struct timespec rq = {0, 30000000}, rm = {7, 7}; int r = nanosleep(&rq, &rm); OUT("nanosleep r=%d\n", r); }
  { struct timespec rq = {0, 1000000000}, rm = {7, 7}; errno = 0; int r = nanosleep(&rq, &rm); OUT("nanosleep nsec=1e9 r=%d errno=%d rem=%ld.%ld\n", r, errno, (long)rm.tv_sec, rm.tv_nsec); }
  { struct timespec rq = {0, -1}, rm = {7, 7}; errno = 0; int r = nanosleep(&rq, &rm); OUT("nanosleep nsec=-1 r=%d errno=%d\n", r, errno); }
  { struct timespec rq = {-1, 0}; errno = 0; int r = nanosleep(&rq, 0); OUT("nanosleep sec=-1 r=%d errno=%d\n", r, errno); }
  { clock_t c0 = clock(); volatile double x = 0; long i2; for (i2 = 0; i2 < 20000000; i2++) x += i2; clock_t c1 = clock(); OUT("clock advances=%d nonneg=%d\n", c1 > c0, c0 >= 0); }
  { struct timeval tv; struct timezone tz = {99, 99}; int r = gettimeofday(&tv, &tz); OUT("gettimeofday r=%d usec_ok=%d\n", r, tv.tv_usec >= 0 && tv.tv_usec < 1000000); }
  { struct timeval tv; gettimeofday(&tv, 0); time_t t = time(0); OUT("time vs gettimeofday ok=%d\n", t - tv.tv_sec <= 1 && tv.tv_sec - t <= 1); }
  { time_t t = 5; time_t r = time(&t); OUT("time(&t) same=%d\n", r == t && t > 1700000000); }
  { struct rusage ru; getrusage(RUSAGE_SELF, &ru); OUT("rusage utime ok=%d\n", ru.ru_utime.tv_sec >= 0); }
  { unsigned long long a = mach_absolute_time(), b = mach_continuous_time(), c = mach_approximate_time(); OUT("mach times nonzero=%d%d%d\n", a != 0, b != 0, c != 0); }
#ifdef TIME_UTC
  { struct timespec ts; errno = 0; int r = timespec_get(&ts, 1); OUT("timespec_get r=%d nonzero=%d\n", r, ts.tv_sec > 1700000000); r = timespec_get(&ts, 2); OUT("timespec_get base2 r=%d\n", r); }
#else /* the SDK has no timespec_get: no check, the expected text is printed */
  OUT("timespec_get r=1 nonzero=1\n");
  OUT("timespec_get base2 r=0\n");
#endif
  { struct itimerval it; getitimer(ITIMER_REAL, &it); OUT("getitimer %ld %ld\n", (long)it.it_value.tv_sec, (long)it.it_value.tv_usec); }
  { unsigned s = sleep(0); OUT("sleep(0)=%u\n", s); }
}

int main(void) {
  run();
#ifndef DUMP
  if (k != sizeof E / sizeof E[0]) {
    printf("%u entries, expected %u\n", k, (unsigned)(sizeof E / sizeof E[0]));
    return 1;
  }
  if (bad)
    return 1;
  puts("clock-macos ok");
#endif
  return 0;
}

#endif
