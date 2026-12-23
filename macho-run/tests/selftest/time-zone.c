/* localtime and mktime for several zones, against the values of glibc (time-zone-table.h, made by
   gen-time-zone-table.c), and the zone variables, TZ handling and the local zone of the host. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "time-zone-table.h"

static int failures, local_done, mk_done;

static void fail(const char* what, const char* tz, long long t, const char* got, const char* want) {
  printf("time-zone: %s: TZ=%s t=%lld\n  got  %s\n  want %s\n", what, tz, t, got, want);
  failures++;
}

static void fmt(char* out, size_t n, const struct tm* t) {
  snprintf(out, n, "%d-%02d-%02d %02d:%02d:%02d wd%d yd%d dst%d off%ld %s", t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, t->tm_hour, t->tm_min,
           t->tm_sec, t->tm_wday, t->tm_yday, t->tm_isdst, (long)t->tm_gmtoff, t->tm_zone);
}

static int fits(long long t) {
  return (long long)(time_t)t == t;
}

int main(void) {
  size_t i;
  char got[128];

  if (access("/usr/share/zoneinfo/Europe/Vienna", R_OK)) {
    puts("time-zone: skipped, no zoneinfo database");
    return 0;
  }

  /* TZ changes are picked up without tzset, as on Darwin. */
  for (i = 0; i < sizeof local_cases / sizeof *local_cases; i++) {
    const struct local_case* c = &local_cases[i];
    time_t t = (time_t)c->t;
    struct tm tm;

    if (!fits(c->t))
      continue;
    local_done++;

    setenv("TZ", c->tz, 1);

    if (!localtime_r(&t, &tm)) {
      fail("localtime_r failed", c->tz, c->t, "NULL", c->want);
      continue;
    }

    fmt(got, sizeof got, &tm);
    if (strcmp(got, c->want))
      fail("localtime_r", c->tz, c->t, got, c->want);

    struct tm* p = localtime(&t);

    if (!p) {
      fail("localtime failed", c->tz, c->t, "NULL", c->want);
      continue;
    }

    fmt(got, sizeof got, p);
    if (strcmp(got, c->want))
      fail("localtime", c->tz, c->t, got, c->want);
  }

  for (i = 0; i < sizeof mk_cases / sizeof *mk_cases; i++) {
    const struct mk_case* c = &mk_cases[i];
    struct tm tm;
    time_t r;
    char want[160];

    mk_done++;
    setenv("TZ", c->tz, 1);
    memset(&tm, 0, sizeof tm);
    tm.tm_year = c->f[0];
    tm.tm_mon = c->f[1];
    tm.tm_mday = c->f[2];
    tm.tm_hour = c->f[3];
    tm.tm_min = c->f[4];
    tm.tm_sec = c->f[5];
    tm.tm_isdst = c->f[6];
    r = mktime(&tm);
    fmt(got, sizeof got, &tm);
    snprintf(want, sizeof want, "%lld %s", c->t, c->want);
    char gotr[160];
    snprintf(gotr, sizeof gotr, "%lld %s", (long long)r, got);

    if (strcmp(gotr, want)) {
      char in[64];

      snprintf(in, sizeof in, "mktime of %d-%02d-%02d %02d:%02d isdst=%d", c->f[0] + 1900, c->f[1] + 1, c->f[2], c->f[3], c->f[4], c->f[6]);
      fail(in, c->tz, c->t, gotr, want);
    }
  }

  /* The zone variables. */
  setenv("TZ", "Europe/Vienna", 1);
  tzset();
  if (strcmp(tzname[0], "CET") || strcmp(tzname[1], "CEST") || timezone != -3600 || !daylight) {
    printf("time-zone: Vienna: tzname %s %s timezone %ld daylight %d\n", tzname[0], tzname[1], timezone, daylight);
    failures++;
  }

  setenv("TZ", "America/New_York", 1);
  tzset();
  if (strcmp(tzname[0], "EST") || strcmp(tzname[1], "EDT") || timezone != 18000 || !daylight) {
    printf("time-zone: New York: tzname %s %s timezone %ld daylight %d\n", tzname[0], tzname[1], timezone, daylight);
    failures++;
  }

  setenv("TZ", "AEST-10AEDT,M10.1.0,M4.1.0/3", 1);
  tzset();
  if (strcmp(tzname[0], "AEST") || strcmp(tzname[1], "AEDT") || timezone != -36000 || !daylight) {
    printf("time-zone: POSIX string: tzname %s %s timezone %ld daylight %d\n", tzname[0], tzname[1], timezone, daylight);
    failures++;
  }

  setenv("TZ", "UTC", 1);
  tzset();
  if (strcmp(tzname[0], "UTC") || timezone != 0 || daylight) {
    printf("time-zone: UTC: tzname %s timezone %ld daylight %d\n", tzname[0], timezone, daylight);
    failures++;
  }

  /* A file path and the forms with a colon; an unknown zone is UTC. */
  time_t t = 1720000000;
  struct tm tm;
  static const struct {
    const char* tz;
    long off;
  } forms[] = {{":Europe/Vienna", 7200}, {"Europe/Vienna", 7200}, {"/usr/share/zoneinfo/Europe/Vienna", 7200},
               {":/usr/share/zoneinfo/Asia/Kolkata", 19800}, {"XYZ", 0}, {"Not/AZone", 0}, {"", 0}, {"<+0330>-3:30", 12600},
               {"EST5", -18000}, {"JST-9", 32400}};

  for (i = 0; i < sizeof forms / sizeof *forms; i++) {
    setenv("TZ", forms[i].tz, 1);
    localtime_r(&t, &tm);
    if (tm.tm_gmtoff != forms[i].off) {
      printf("time-zone: TZ=\"%s\": gmtoff %ld, want %ld\n", forms[i].tz, (long)tm.tm_gmtoff, forms[i].off);
      failures++;
    }
  }

  /* Without TZ: the zone of the host (/etc/localtime). WINTER and SUMMER are its "%z/%Z" for 1700000000 and
     1720000000. */
  unsetenv("TZ");
  if (getenv("WINTER") && strcmp(getenv("WINTER"), "-")) {
    const char* want[2] = {getenv("WINTER"), getenv("SUMMER")};
    time_t ts[2] = {1700000000, 1720000000};

    for (i = 0; i < 2; i++) {
      char z[64];

      localtime_r(&ts[i], &tm);
      snprintf(z, sizeof z, "%c%02ld%02ld/%s", tm.tm_gmtoff < 0 ? '-' : '+', labs(tm.tm_gmtoff) / 3600, labs(tm.tm_gmtoff) / 60 % 60, tm.tm_zone);

      if (strcmp(z, want[i])) {
        printf("time-zone: host zone: got \"%s\", want \"%s\"\n", z, want[i]);
        failures++;
      }
    }
  }

  /* gmtime and timegm do not depend on the zone. */
  setenv("TZ", "America/New_York", 1);
  t = 1720000000;
  gmtime_r(&t, &tm);
  if (tm.tm_hour != 9 || tm.tm_gmtoff != 0 || tm.tm_isdst || strcmp(tm.tm_zone, "UTC")) {
    printf("time-zone: gmtime_r: hour %d gmtoff %ld zone %s\n", tm.tm_hour, (long)tm.tm_gmtoff, tm.tm_zone);
    failures++;
  }

  tm.tm_hour = 33; /* normalizes to the next day */
  if (timegm(&tm) != 1720000000 + 24 * 3600 || tm.tm_hour != 9 || tm.tm_mday != 4) {
    printf("time-zone: timegm: %d %d\n", tm.tm_mday, tm.tm_hour);
    failures++;
  }

  /* timelocal ignores the tm_isdst 0 that timegm left: daylight saving time is in effect (4 hours here) */
  if (timelocal(&tm) != 1720000000 + 24 * 3600 + 4 * 3600) {
    printf("time-zone: timelocal\n");
    failures++;
  }

  if (failures)
    return 1;
  printf("time-zone: ok (%d localtime, %d mktime cases)\n", local_done, mk_done);
  return 0;
}
