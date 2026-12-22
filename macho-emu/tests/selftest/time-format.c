/* asctime, ctime, difftime, gmtime and timegm for extreme values, strptime conversions, gettimeofday with a
   zone and nanosleep. The expected values also hold with glibc. */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static int failures;

#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      printf("time-format: line %d: %s\n", __LINE__, #c);         \
      failures++;                                                 \
    }                                                             \
  } while (0)

static int parses(const char* in, const char* fmt, const char* want_rest, struct tm* t) {
  memset(t, 0, sizeof *t);
  t->tm_mday = 1;
  const char* e = strptime(in, fmt, t);

  if (!e || strcmp(e, want_rest)) {
    printf("time-format: strptime(\"%s\", \"%s\") returned %s\n", in, fmt, e ? e : "NULL");
    failures++;
    return 0;
  }

  return 1;
}

static int fails(const char* in, const char* fmt) {
  struct tm t;

  memset(&t, 0, sizeof t);
  if (strptime(in, fmt, &t)) {
    printf("time-format: strptime(\"%s\", \"%s\") did not fail\n", in, fmt);
    failures++;
    return 0;
  }

  return 1;
}

int main(void) {
  struct tm t;
  time_t s;
  char buf[64];

  setenv("TZ", "Europe/Vienna", 1);

  /* asctime, ctime */
  s = 0;
  gmtime_r(&s, &t);
  CHECK(!strcmp(asctime(&t), "Thu Jan  1 00:00:00 1970\n"));
  CHECK(!strcmp(asctime_r(&t, buf), "Thu Jan  1 00:00:00 1970\n"));
  CHECK(!strcmp(ctime(&s), "Thu Jan  1 01:00:00 1970\n"));
  s = 1720000000;
  CHECK(!strcmp(ctime_r(&s, buf), "Wed Jul  3 11:46:40 2024\n"));
  s = -1;
  CHECK(!strcmp(ctime(&s), "Thu Jan  1 00:59:59 1970\n"));

  /* difftime */
  CHECK(difftime(10, 4) == 6.0 && difftime(4, 10) == -6.0);

  /* gmtime and timegm */
  s = -86400LL * 366;
  CHECK(gmtime_r(&s, &t) && t.tm_year == 68 && t.tm_mon == 11 && t.tm_mday == 31 && t.tm_wday == 2 && t.tm_yday == 365);
  if (sizeof(time_t) == 8) {
    s = 253402300799LL; /* 9999-12-31 23:59:59 */
    CHECK(gmtime_r(&s, &t) && t.tm_year == 8099 && t.tm_mon == 11 && t.tm_mday == 31 && t.tm_hour == 23 && t.tm_wday == 5);
    s = 951782400; /* 2000-02-29 */
    CHECK(gmtime_r(&s, &t) && t.tm_mon == 1 && t.tm_mday == 29 && t.tm_yday == 59);
    memset(&t, 0, sizeof t);
    t.tm_year = 100;
    t.tm_mon = 13; /* February 2001 */
    t.tm_mday = 29;
    CHECK(timegm(&t) == 983404800 && t.tm_year == 101 && t.tm_mon == 2 && t.tm_mday == 1);
    memset(&t, 0, sizeof t);
    t.tm_year = 1900 - 1900;
    t.tm_mday = 1;
    CHECK(timegm(&t) == -2208988800LL);
  }

  /* strptime */
  if (parses("2024-07-03 11:46:40", "%Y-%m-%d %H:%M:%S", "", &t))
    CHECK(t.tm_year == 124 && t.tm_mon == 6 && t.tm_mday == 3 && t.tm_hour == 11 && t.tm_min == 46 && t.tm_sec == 40 && t.tm_wday == 3 && t.tm_yday == 184);
  if (parses("Wednesday, March 5, 25 rest", "%A, %B %d, %y", " rest", &t))
    CHECK(t.tm_year == 125 && t.tm_mon == 2 && t.tm_mday == 5 && t.tm_wday == 3);
  if (parses("sun jan 07", "%a %b %e", "", &t))
    CHECK(t.tm_wday == 0 && t.tm_mon == 0 && t.tm_mday == 7);
  if (parses("12/31/99", "%D", "", &t))
    CHECK(t.tm_year == 99 && t.tm_mon == 11 && t.tm_mday == 31);
  if (parses("12/31/68", "%D", "", &t))
    CHECK(t.tm_year == 168);
  if (parses("01:05:09 PM", "%I:%M:%S %p", "", &t))
    CHECK(t.tm_hour == 13 && t.tm_min == 5 && t.tm_sec == 9);
  if (parses("12:00 AM", "%I:%M %p", "", &t))
    CHECK(t.tm_hour == 0);
  if (parses("12:00 pm", "%I:%M %p", "", &t))
    CHECK(t.tm_hour == 12);
  if (parses("23:59", "%R", "", &t))
    CHECK(t.tm_hour == 23 && t.tm_min == 59);
  if (parses("23:59:58", "%T", "", &t))
    CHECK(t.tm_sec == 58);
  if (parses("2024-02-29", "%F", "", &t))
    CHECK(t.tm_yday == 59 && t.tm_wday == 4);
  if (parses("061 2024", "%j %Y", "", &t))
    CHECK(t.tm_mon == 2 && t.tm_mday == 1 && t.tm_yday == 60);
  if (parses("061 2023", "%j %Y", "", &t))
    CHECK(t.tm_mon == 2 && t.tm_mday == 2 && t.tm_yday == 60);
  if (parses("20 24", "%C %y", "", &t))
    CHECK(t.tm_year == 124);
  if (parses("19 99", "%C %y", "", &t))
    CHECK(t.tm_year == 99);
  if (parses("3", "%w", "", &t))
    CHECK(t.tm_wday == 3);
  if (parses("7", "%u", "", &t))
    CHECK(t.tm_wday == 0);
  if (parses("  5", "%e", "", &t))
    CHECK(t.tm_mday == 5);
  if (parses("7 rest", "%k%n", "rest", &t))
    CHECK(t.tm_hour == 7);
  fails("5\t\n 6", "%d %t%m"); /* the space of the format takes all the white space, %t wants some more (as on macOS) */
  if (parses("10%", "%d%%", "", &t))
    CHECK(t.tm_mday == 10);
  parses("+0530", "%z", "", &t); /* macOS ends in timegm and localtime of the fields: no tm_gmtoff of the string */
  fails("-08:00", "%z");
  fails("Z", "%z");
  fails("UTC", "%Z"); /* only GMT and the names of the zone (CET, CEST here) */
  parses("GMT", "%Z", "", &t);
  if (parses("CEST", "%Z", "", &t))
    CHECK(t.tm_isdst == 1);
  if (parses("Mon Jun  3 10:20:30 2024", "%c", "", &t))
    CHECK(t.tm_year == 124 && t.tm_mon == 5 && t.tm_mday == 3 && t.tm_hour == 10 && t.tm_wday == 1);
  if (parses("10:20:30", "%X", "", &t))
    CHECK(t.tm_sec == 30);
  if (parses("06/03/24", "%x", "", &t))
    CHECK(t.tm_mon == 5 && t.tm_mday == 3);
  if (parses("10:20:30 AM", "%r", "", &t))
    CHECK(t.tm_hour == 10);
  if (parses("27 3 2024", "%U %w %Y", "", &t))  /* the Wednesday of Sunday-based week 27 */
    CHECK(t.tm_mon == 6 && t.tm_mday == 10 && t.tm_yday == 191);
  if (parses("27 3 2024", "%W %w %Y", "", &t))  /* the Wednesday of Monday-based week 27 */
    CHECK(t.tm_mon == 6 && t.tm_mday == 3 && t.tm_yday == 184);
  if (parses("1720000000", "%s", "", &t))
    CHECK(t.tm_hour == 11 && t.tm_mday == 3 && t.tm_gmtoff == 7200);

  CHECK(parses("2024-07-03T08:00", "%Y-%m-%dT%H:%M", "", &t) && t.tm_hour == 8);
  if (parses("2024", "%EY", "", &t))
    CHECK(t.tm_year == 124);
  fails("2024-13-01", "%Y-%m-%d");
  fails("32", "%d");
  fails("24:00", "%H:%M");
  fails("abc", "%d");
  fails("Foo", "%a");
  fails("2024", "%Y-%m");
  fails("+5", "%z");
  fails("XYZ", "%Z");
  fails("10 ", "%d x");

  /* gettimeofday fills the zone with 0 */
  {
    struct timeval tv;
    struct timezone tz = {5, 5};

    CHECK(gettimeofday(&tv, &tz) == 0 && tz.tz_minuteswest == 0 && tz.tz_dsttime == 0);
  }

  /* nanosleep */
  {
    struct timespec req = {0, 20000000}, rem = {0, 0};

    CHECK(nanosleep(&req, &rem) == 0);
    req.tv_nsec = 1000000000;
    CHECK(nanosleep(&req, &rem) == -1 && errno == EINVAL);
  }

  if (failures)
    return 1;
  puts("time-format: ok");
  return 0;
}
