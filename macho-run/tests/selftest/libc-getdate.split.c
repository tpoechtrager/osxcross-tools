//--- libc-getdate.c
/* getdate with DATEMSK and getdate_err, and fnmatch with a bracket that has no closing ], compared with macOS 26
   (libc-getdate.expected). Only results that do not depend on the time of the run are printed: results relative to
   the current time print only the time of day. */
#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>

extern int getdate_err;
struct tm* getdate(const char*);

static void put(const char* in, int show_time, int rel)
{
  struct tm* t = getdate(in);
  if (!t)
    {
      printf("getdate \"%s\": NULL err %d\n", in, getdate_err);
      return;
    }
  printf("getdate \"%s\":", in);
  if (!rel)
    printf(" %04d-%02d-%02d", t->tm_year + 1900, t->tm_mon + 1, t->tm_mday);
  if (show_time)
    printf(" %02d:%02d:%02d", t->tm_hour, t->tm_min, t->tm_sec);
  if (!rel)
    printf(" wday %d yday %d", t->tm_wday, t->tm_yday);
  printf(" isdst %d\n", t->tm_isdst);
}

static void mk(const char* name, const char* text)
{
  FILE* f = fopen(name, "w");
  fputs(text, f);
  fclose(f);
}

int main(void)
{
  char dir[64], path[96];
  snprintf(dir, sizeof dir, "/tmp/mrun-getdate-%d", (int)getpid());
  mkdir(dir, 0700);
  snprintf(path, sizeof path, "%s/msk", dir);
  setenv("TZ", "UTC", 1);
  tzset();

  unsetenv("DATEMSK");
  put("2020-01-02", 0, 0);
  setenv("DATEMSK", "/nonexistent", 1);
  put("2020-01-02", 0, 0);
  setenv("DATEMSK", dir, 1);
  put("2020-01-02", 0, 0);

  mk(path, "%Y-%m-%d\n%H:%M:%S\n%d/%m/%y %H:%M\n%B %d\n");
  setenv("DATEMSK", path, 1);
  put("2020-01-02", 0, 0);
  put("2020-01-02 junk", 0, 0);
  put("13:45:10", 1, 1);
  put("03/04/21 05:06", 1, 0);
  put("nonsense", 0, 0);
  put("", 0, 0);
  put("2020-02-30", 0, 0);
  put("2020-02-31", 0, 0);
  put("2021-02-29", 0, 0);
  put("2020-02-29", 0, 0);

  mk(path, "");
  put("2020-01-02", 0, 0);
  mk(path, "%Y\n");
  put("1999", 0, 0);
  mk(path, "%d %b\n");
  mk(path, "%H\n");
  put("7", 1, 1);
  mk(path, "%y\n");
  put("99", 0, 0);

  printf("fnmatch:\n");
  static const char* pat[] = {"[a-", "[a", "[", "[!", "a[", "a[b", "[a-]", "[a-z"};
  static const char* str[] = {"a", "[", "a[", "b", ""};
  for (int i = 0; i < 8; i++)
    {
      printf("  \"%s\":", pat[i]);
      for (int j = 0; j < 5; j++)
        printf(" %d", fnmatch(pat[i], str[j], 0));
      printf("\n");
    }
  printf("  \"*[\" \"ab\": %d\n", fnmatch("*[", "ab", 0));
  unlink(path);
  rmdir(dir);
  return 0;
}
//--- libc-getdate.expected
getdate "2020-01-02": NULL err 1
getdate "2020-01-02": NULL err 2
getdate "2020-01-02": NULL err 4
getdate "2020-01-02": 2020-01-02 wday 4 yday 1 isdst 0
getdate "2020-01-02 junk": 2020-01-02 wday 4 yday 1 isdst 0
getdate "13:45:10": 13:45:10 isdst 0
getdate "03/04/21 05:06": 2021-04-03 05:06:00 wday 6 yday 92 isdst 0
getdate "nonsense": NULL err 7
getdate "": NULL err 7
getdate "2020-02-30": NULL err 8
getdate "2020-02-31": NULL err 8
getdate "2021-02-29": NULL err 8
getdate "2020-02-29": 2020-02-29 wday 6 yday 59 isdst 0
getdate "2020-01-02": NULL err 7
getdate "1999": 1999-01-01 wday 5 yday 0 isdst 0
getdate "7": 07:00:00 isdst 0
getdate "99": 1999-01-01 wday 5 yday 0 isdst 0
fnmatch:
  "[a-": 2 2 2 2 1
  "[a": 2 2 2 2 1
  "[": 2 2 2 2 1
  "[!": 2 2 2 2 1
  "a[": 1 1 2 1 1
  "a[b": 1 1 2 1 1
  "[a-]": 0 1 1 1 1
  "[a-z": 2 2 2 2 1
  "*[" "ab": 2
