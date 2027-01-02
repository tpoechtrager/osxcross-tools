/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* getdate with DATEMSK and getdate_err, compared with macOS 26. The first template of the DATEMSK file that
   strptime accepts wins; text after the match is ignored. Fields the input leaves out come from the current time
   and the result is moved to the next time that fits, as far as measured: a minute below the current one adds an
   hour, a month below the current one adds a year, a weekday alone is the next such day (today included). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

int getdate_err;

static int month_days(int year, int mon) {
  static const int d[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  int leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
  return d[mon] + (mon == 1 && leap);
}

struct tm* getdate(const char* input) {
  static struct tm result;
  const char* msk = getenv("DATEMSK");
  struct stat st;
  struct tm now, t;
  time_t n;
  char line[1024];
  FILE* f;
  int matched = 0;

  if (!msk || !*msk) {
    getdate_err = 1;
    return 0;
  }
  if (!(f = fopen(msk, "r"))) {
    getdate_err = 2;
    return 0;
  }
  if (fstat(fileno(f), &st) < 0) {
    fclose(f);
    getdate_err = 3;
    return 0;
  }
  if (!S_ISREG(st.st_mode)) {
    fclose(f);
    getdate_err = 4;
    return 0;
  }
  time(&n);
  localtime_r(&n, &now);
  while (fgets(line, sizeof line, f)) {
    size_t len = strlen(line);

    if (len && line[len - 1] == '\n')
      line[--len] = 0;
    if (!len)
      continue;
    memset(&t, -1, sizeof t);
    if (strptime(input, line, &t)) {
      matched = 1;
      break;
    }
  }
  if (ferror(f)) {
    fclose(f);
    getdate_err = 5;
    return 0;
  }
  fclose(f);
  if (!matched) {
    getdate_err = 7;
    return 0;
  }

  int has_year = t.tm_year != -1, has_mon = t.tm_mon != -1, has_mday = t.tm_mday != -1;
  int has_hour = t.tm_hour != -1, has_min = t.tm_min != -1, has_sec = t.tm_sec != -1;
  int has_wday = t.tm_wday != -1;
  int year = has_year ? t.tm_year : now.tm_year, mon = has_mon ? t.tm_mon : now.tm_mon, mday = 0;

  if (has_year || has_mon || has_mday) {
    if (has_year && !has_mon)
      mon = 0;
    if (!has_year && mon < now.tm_mon)
      year++;
    mday = has_mday ? t.tm_mday : (has_year || has_mon ? 1 : now.tm_mday);
  }
  if (mday && mday > month_days(year + 1900, mon)) {
    getdate_err = 8;
    return 0;
  }

  result = now;
  result.tm_year = year;
  result.tm_mon = mon;
  result.tm_mday = mday ? mday : now.tm_mday;
  if (has_hour || has_min || has_sec) {
    result.tm_hour = has_hour ? t.tm_hour : now.tm_hour;
    result.tm_min = has_min ? t.tm_min : (has_hour ? 0 : now.tm_min);
    result.tm_sec = has_sec ? t.tm_sec : 0;
    if (!has_hour && has_min && t.tm_min < now.tm_min)
      result.tm_hour++;
    else if (!has_hour && !has_min && has_sec && t.tm_sec < now.tm_sec)
      result.tm_min++;
    else if (has_hour && t.tm_hour < now.tm_hour && !has_year && !has_mon && !has_mday && !has_wday)
      result.tm_mday++;
  }
  if (has_wday && !has_year && !has_mon && !has_mday)
    result.tm_mday += (t.tm_wday - now.tm_wday + 7) % 7;
  result.tm_isdst = -1;
  mktime(&result);
  return &result;
}
