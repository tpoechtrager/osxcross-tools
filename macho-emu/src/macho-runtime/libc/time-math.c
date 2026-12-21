#include <stdint.h>
#include <time.h>
#include <sys/time.h>
#include <errno.h>
#include <string.h>
#include <stdio.h>

extern int emu_info(uintptr_t, void*, unsigned);

struct tm* gmtime_r(const time_t* stamp, struct tm* t) {
  int64_t seconds = *stamp;
  int v[8];
  int e = emu_info((uintptr_t)&seconds, v, 10);

  if (e) {
    errno = e;
    return NULL;
  }

  memset(t, 0, sizeof *t);
  t->tm_sec = v[0];
  t->tm_min = v[1];
  t->tm_hour = v[2];
  t->tm_mday = v[3];
  t->tm_mon = v[4];
  t->tm_year = v[5];
  t->tm_wday = v[6];
  t->tm_yday = v[7];
  t->tm_zone = "UTC";
  return t;
}

struct tm* gmtime(const time_t* stamp) {
  static struct tm result;
  return gmtime_r(stamp, &result);
}

struct tm* localtime_r(const time_t* stamp, struct tm* t) {
  return gmtime_r(stamp, t);
}

struct tm* localtime(const time_t* stamp) {
  return gmtime(stamp);
}

char* asctime_r(const struct tm* t, char* buf) {
  static const char day[7][4] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  static const char mon[12][4] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                  "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

  if ((unsigned)t->tm_wday > 6 || (unsigned)t->tm_mon > 11) {
    errno = EOVERFLOW;
    return NULL;
  }
  snprintf(buf, 26, "%.3s %.3s%3d %.2d:%.2d:%.2d %d\n", day[t->tm_wday], mon[t->tm_mon], t->tm_mday,
           t->tm_hour, t->tm_min, t->tm_sec, 1900 + t->tm_year);
  return buf;
}

char* asctime(const struct tm* t) {
  static char buf[26];
  return asctime_r(t, buf);
}

extern int emu_clock_ns(int id, uint64_t* ns);

int gettimeofday(struct timeval* tv, void* zone) {
  uint64_t ns = 0;
  (void)zone;

  if (!tv)
    return 0;
  emu_clock_ns(0, &ns);
  tv->tv_sec = (long)(ns / 1000000000u);
  tv->tv_usec = (int)(ns % 1000000000u / 1000);
  return 0;
}
