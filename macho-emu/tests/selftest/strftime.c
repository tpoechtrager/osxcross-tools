// strftime in the C locale (TZ=UTC unless a check sets another zone): every conversion for dates around leap days, year ends and the
// ISO weeks of 2004 and 2025, against strings that glibc produced for the same times; %z, flags and unknown conversions as on macOS.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static const char* const FMT = "%a|%A|%b|%B|%c|%C|%d|%D|%e|%F|%g|%G|%H|%I|%j|%m|%M|%p|%r|%R|%S|%T|%u|%U|%V|%w|%W|%x|%X|%y|%Y|%%|%h|%n|%t|%k|%l";
static const struct { time_t t; const char* want; } T[] = {
    {0, "Thu|Thursday|Jan|January|Thu Jan  1 00:00:00 1970|19|01|01/01/70| 1|1970-01-01|70|1970|00|12|001|01|00|AM|12:00:00 AM|00:00|00|00:00:00|4|00|01|4|00|01/01/70|00:00:00|70|1970|%|Jan|\n|\t| 0|12"},
    {1000000000, "Sun|Sunday|Sep|September|Sun Sep  9 01:46:40 2001|20|09|09/09/01| 9|2001-09-09|01|2001|01|01|252|09|46|AM|01:46:40 AM|01:46|40|01:46:40|7|36|36|0|36|09/09/01|01:46:40|01|2001|%|Sep|\n|\t| 1| 1"},
    {1709251199, "Thu|Thursday|Feb|February|Thu Feb 29 23:59:59 2024|20|29|02/29/24|29|2024-02-29|24|2024|23|11|060|02|59|PM|11:59:59 PM|23:59|59|23:59:59|4|08|09|4|09|02/29/24|23:59:59|24|2024|%|Feb|\n|\t|23|11"},
    {1735689599, "Tue|Tuesday|Dec|December|Tue Dec 31 23:59:59 2024|20|31|12/31/24|31|2024-12-31|25|2025|23|11|366|12|59|PM|11:59:59 PM|23:59|59|23:59:59|2|52|01|2|53|12/31/24|23:59:59|24|2024|%|Dec|\n|\t|23|11"},
    {1104537600, "Sat|Saturday|Jan|January|Sat Jan  1 00:00:00 2005|20|01|01/01/05| 1|2005-01-01|04|2004|00|12|001|01|00|AM|12:00:00 AM|00:00|00|00:00:00|6|00|53|6|00|01/01/05|00:00:00|05|2005|%|Jan|\n|\t| 0|12"},
    {1230768000, "Thu|Thursday|Jan|January|Thu Jan  1 00:00:00 2009|20|01|01/01/09| 1|2009-01-01|09|2009|00|12|001|01|00|AM|12:00:00 AM|00:00|00|00:00:00|4|00|01|4|00|01/01/09|00:00:00|09|2009|%|Jan|\n|\t| 0|12"},
    {1262303999, "Thu|Thursday|Dec|December|Thu Dec 31 23:59:59 2009|20|31|12/31/09|31|2009-12-31|09|2009|23|11|365|12|59|PM|11:59:59 PM|23:59|59|23:59:59|4|52|53|4|52|12/31/09|23:59:59|09|2009|%|Dec|\n|\t|23|11"},
};
int main(void) {
  char buf[256];
  setenv("TZ", "UTC", 1); // %s is mktime, which takes the fields as local time
  for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) {
    struct tm tm;
    if (!gmtime_r(&T[i].t, &tm)) return 1;
    size_t n = strftime(buf, sizeof buf, FMT, &tm);
    if (n != strlen(T[i].want) || strcmp(buf, T[i].want)) {
      printf("%u: got  %s\nwant %s\n", i, buf, T[i].want);
      return 2;
    }
  }
  struct tm tm;
  time_t t = 0;
  gmtime_r(&t, &tm);
  tm.tm_zone = "UTC";
  tm.tm_gmtoff = -(5 * 3600 + 30 * 60);
  // %z is the offset of the zone, not tm_gmtoff
  if (strftime(buf, sizeof buf, "%Z %z", &tm) != 9 || strcmp(buf, "UTC +0000")) return 3;
  tm.tm_isdst = -1;
  if (strftime(buf, sizeof buf, "%z", &tm) != 0 || buf[0]) return 4;
  tm.tm_isdst = 0;
  // the buffer is too small: 0; exactly large enough: the length without the NUL
  if (strftime(buf, 4, "%Y", &tm) != 0) return 5;
  if (strftime(buf, 5, "%Y", &tm) != 4 || strcmp(buf, "1970")) return 6;
  if (strftime(buf, sizeof buf, "%EY %Oy", &tm) != 7 || strcmp(buf, "1970 70")) return 7;
  time_t t2 = 1000000000;
  gmtime_r(&t2, &tm);
  if (strftime(buf, sizeof buf, "%s", &tm) != 10 || strcmp(buf, "1000000000")) return 8;
  // one flag and one modifier in any order, a second one is an unknown conversion
  if (strftime(buf, sizeof buf, "%E-d|%--d|%-EEd|%EOd|%_-d|%q|%-z|%_z", &tm) != 24 || strcmp(buf, "9|-d|Ed|Od|-d|q|+0|+   0")) return 11;
  // years before 1000 and before 0
  tm.tm_year = -1950;
  if (strftime(buf, sizeof buf, "%Y %C %y %G %F", &tm) != 26 || strcmp(buf, "-050 -0 50 -050 -050-09-09")) return 12;
  tm.tm_year = 101;
  // without tm_zone, %Z is tzname of the local zone for tm_isdst
  setenv("TZ", "EST5EDT", 1);
  tzset();
  tm.tm_zone = NULL;
  tm.tm_isdst = 1;
  if (strftime(buf, sizeof buf, "%Z", &tm) != 3 || strcmp(buf, "EDT")) return 9;
  tm.tm_isdst = 0;
  if (strftime(buf, sizeof buf, "%Z", &tm) != 3 || strcmp(buf, "EST")) return 10;
  puts("strftime: ok");
  return 0;
}
