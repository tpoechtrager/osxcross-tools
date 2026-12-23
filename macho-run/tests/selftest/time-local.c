/* localtime, mktime and strftime's %z around the changes of daylight saving time, with zone files and with POSIX rules in
   TZ, and the corner cases of strptime. The .expected file is the output on macOS 27. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void print_tm(const char* what, const struct tm* t) {
  char zone[16];

  strftime(zone, sizeof zone, "%z", t);
  printf("%s %d-%d-%d %d:%d:%d w%d y%d dst%d %s %s\n", what, t->tm_year, t->tm_mon, t->tm_mday, t->tm_hour, t->tm_min,
         t->tm_sec, t->tm_wday, t->tm_yday, t->tm_isdst, t->tm_zone, zone);
}

int main(void) {
  static const char* const zones[] = {"UTC", "Europe/Vienna", "America/New_York", "Australia/Lord_Howe", "Europe/Dublin",
                                      "EST5EDT,M3.2.0,M11.1.0", "JST-9"};
  static const int times[] = {0, 1711846799, 1711846800, 1729990799, 1729990800, 1729994400, 1700000000};
  /* second, minute, hour, day, month, year: times that do not exist, exist twice or have to be normalised */
  static const struct tm local[] = {{0, 30, 2, 31, 2, 124}, {0, 30, 2, 27, 9, 124}, {0, 30, 1, 3, 10, 124},
                                    {0, 30, 2, 10, 2, 124}, {0, 45, 1, 7, 3, 124},  {-1, 0, 0, 1, 0, 100},
                                    {61, 61, 25, 32, 13, 120}};
  static const char* const parse[][2] = {
    {"12:", "%H:%M"}, {"5 ", "%H%M"},     {"0 AM", "%I %p"},   {"-5 2024", "%y %Y"}, {"+2024", "%Y"},
    {"  5", "%d"},    {" 5", "%d"},       {"   5", "%e"},      {"-2024", "%Y"},      {"20245", "%Y"},
    {"12", "%S"},     {"2024-02-3", "%F"}, {"+0100", "%z"},     {"60", "%M"},         {"", "%M"}};

  for (size_t z = 0; z < sizeof zones / sizeof *zones; z++) {
    setenv("TZ", zones[z], 1);
    tzset();
    printf("== %s [%s] [%s] %ld %d\n", zones[z], tzname[0], tzname[1], timezone, daylight);

    for (size_t i = 0; i < sizeof times / sizeof *times; i++) {
      time_t t = times[i];
      struct tm tm = *localtime(&t), copy;

      print_tm("localtime", &tm);
      for (int dst = -1; dst < 2; dst++) {
        copy = tm;
        copy.tm_isdst = dst;
        printf("mktime %d: %lld\n", dst, (long long)mktime(&copy));
      }
      copy = tm;
      copy.tm_isdst = !tm.tm_isdst;
      printf("timelocal: %lld\n", (long long)timelocal(&copy));
    }

    for (size_t i = 0; i < sizeof local / sizeof *local; i++)
      for (int dst = -1; dst < 2; dst++) {
        struct tm tm = local[i];

        tm.tm_isdst = dst;
        printf("%lld ", (long long)mktime(&tm));
        print_tm("mktime", &tm);
      }
  }

  for (size_t i = 0; i < sizeof parse / sizeof *parse; i++) {
    struct tm tm = {0};
    char* end = strptime(parse[i][0], parse[i][1], &tm);

    printf("strptime \"%s\" \"%s\": ", parse[i][0], parse[i][1]);
    if (end)
      printf("%d %d-%d-%d %d:%d:%d\n", (int)(end - parse[i][0]), tm.tm_year, tm.tm_mon, tm.tm_mday, tm.tm_hour, tm.tm_min,
             tm.tm_sec);
    else
      printf("NULL\n");
  }

  return 0;
}
