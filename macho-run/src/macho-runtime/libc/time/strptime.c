/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* strptime with the conversions of Darwin's strptime(3), which is the BSD function: the century of %C with %y, %j, %s,
   %z with four digits, and tm_wday and tm_yday computed when the date is complete. The names and formats are those of
   LC_TIME (libc/locale/locale.c), those of C without a locale. As on macOS, %p changes the hour that is there, so a later %I
   replaces it. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <mrun-locale.h>

static const char* const day_abbr[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static const char* const day_full[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char* const mon_abbr[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static const char* const mon_full[12] = {"January", "February", "March",     "April",   "May",      "June",
                                         "July",    "August",   "September", "October", "November", "December"};

static int64_t floor_div(int64_t a, int64_t b) {
  int64_t q = a / b;

  return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q;
}

static int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
  y -= m <= 2;
  int64_t era = floor_div(y, 400);
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

  return era * 146097 + (int64_t)doe - 719468;
}

static int is_leap(int64_t y) {
  return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

static const int start_of_month[2][13] = {{0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365},
                                          {0, 31, 60, 91, 121, 152, 182, 213, 244, 274, 305, 335, 366}};

#define F_YEAR 1
#define F_MONTH 2
#define F_MDAY 4
#define F_YDAY 8
#define F_WDAY 16

static int is_space(int c) {
  return c == ' ' || (c >= '\t' && c <= '\r');
}

static int is_digit(int c) {
  return c >= '0' && c <= '9';
}

static int lc(int c) {
  return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int prefix_nocase(const char* s, const char* name) {
  size_t k = 0;

  while (name[k] && lc((unsigned char)s[k]) == lc((unsigned char)name[k]))
    k++;
  return name[k] ? 0 : (int)k;
}

/* A full name of the locale (FULL + i of LC_TIME) or an abbreviation (ABBR + i), else those of C, in any case: the
   index, or -1; advances *s. */
static int match_name(const char** s, int full, int abbr, const char* const* c_full, const char* const* c_abbr, int count) {
  int i, k;

  for (i = 0; i < count; i++) {
    if ((k = prefix_nocase(*s, mrun_time_string(MRUN_CURRENT_LOCALE, full + i, c_full[i])))) {
      *s += k;
      return i;
    }
  }

  for (i = 0; i < count; i++) {
    if ((k = prefix_nocase(*s, mrun_time_string(MRUN_CURRENT_LOCALE, abbr + i, c_abbr[i])))) {
      *s += k;
      return i;
    }
  }

  return -1;
}

/* Up to len digits; -1 if there is none. */
static int digits(const char** s, int len) {
  int v = 0;

  if (!is_digit((unsigned char)**s))
    return -1;
  for (; len && is_digit((unsigned char)**s); len--, (*s)++)
    v = v * 10 + (**s - '0');
  return v;
}

/* The number of a year or century field: at most LEN characters, a sign included. 0 if there is none. */
static int signed_field(const char** s, int len, int* value) {
  const char* p = *s;
  int neg = *p == '-';

  if (neg || *p == '+') {
    p++;
    len--;
  }
  if ((*value = digits(&p, len)) < 0)
    return 0;
  if (neg)
    *value = -*value;
  *s = p;
  return 1;
}

struct state {
  int flags, gmt, century, relyear, week, day_offset; /* week: the number of %U or %W, day_offset: 0 (%U) or 1 (%W) */
};

static const char* parse_tm(const char* buf, const char* fmt, struct tm* tm, struct state* st) {
  int c, i;

  while (*fmt) {
    if (is_space((unsigned char)*fmt)) {
      while (*buf && is_space((unsigned char)*buf))
        buf++;
      fmt++;
      continue;
    }

    if (*fmt != '%') {
      if (*fmt++ != *buf++)
        return NULL;
      continue;
    }

    fmt++;
    while (*fmt == 'E' || *fmt == 'O')
      fmt++;

    switch (c = *fmt++) {
      case '%':
        if (*buf++ != '%')
          return NULL;
        break;
      case '+':
        if (!(buf = parse_tm(buf, "%a %b %e %H:%M:%S %Z %Y", tm, st)))
          return NULL;
        st->flags |= F_WDAY | F_MONTH | F_MDAY | F_YEAR;
        break;
      case 'C':
        if (!signed_field(&buf, 2, &i))
          return NULL;
        st->century = i;
        break;
      case 'c':
        if (!(buf = parse_tm(buf, mrun_time_string(MRUN_CURRENT_LOCALE, MRUN_TIME_C, "%a %b %e %H:%M:%S %Y"), tm, st)))
          return NULL;
        st->flags |= F_WDAY | F_MONTH | F_MDAY | F_YEAR;
        break;
      case 'D':
      case 'x': {
        const char* format = "%m/%d/%y";

        if (c == 'x')
          format = mrun_time_string(MRUN_CURRENT_LOCALE, MRUN_TIME_DATE, format);
        if (!(buf = parse_tm(buf, format, tm, st)))
          return NULL;
        st->flags |= F_MONTH | F_MDAY | F_YEAR;
        break;
      }
      case 'F':
        if (!(buf = parse_tm(buf, "%Y-%m-%d", tm, st)))
          return NULL;
        st->flags |= F_MONTH | F_MDAY | F_YEAR;
        break;
      case 'R':
        if (!(buf = parse_tm(buf, "%H:%M", tm, st)))
          return NULL;
        break;
      case 'r':
        if (!(buf = parse_tm(buf, mrun_time_string(MRUN_CURRENT_LOCALE, MRUN_TIME_AMPM, "%I:%M:%S %p"), tm, st)))
          return NULL;
        break;
      case 'T':
      case 'X': {
        const char* format = "%H:%M:%S";

        if (c == 'X')
          format = mrun_time_string(MRUN_CURRENT_LOCALE, MRUN_TIME_X, format);
        if (!(buf = parse_tm(buf, format, tm, st)))
          return NULL;
        break;
      }
      case 'n':
      case 't':
        if (!is_space((unsigned char)*buf))
          return NULL;
        while (is_space((unsigned char)*buf))
          buf++;
        break;
      case 'j':
        if ((i = digits(&buf, 3)) < 1 || i > 366)
          return NULL;
        tm->tm_yday = i - 1;
        st->flags |= F_YDAY;
        break;
      case 'M':
      case 'S':
        if (!*buf || is_space((unsigned char)*buf)) /* as in the BSD function: a missing minute or second is accepted */
          break;
        if ((i = digits(&buf, 2)) < 0 || i > (c == 'M' ? 59 : 60))
          return NULL;
        if (c == 'M')
          tm->tm_min = i;
        else
          tm->tm_sec = i;
        break;
      case 'H':
      case 'k':
        if ((i = digits(&buf, 2)) < 0 || i > 23)
          return NULL;
        tm->tm_hour = i;
        break;
      case 'I':
      case 'l':
        if ((i = digits(&buf, 2)) < 0 || i > 12)
          return NULL;
        tm->tm_hour = i;
        break;
      case 'p': {
        const char* am = mrun_time_string(MRUN_CURRENT_LOCALE, MRUN_TIME_AM, "AM");
        const char* pm = mrun_time_string(MRUN_CURRENT_LOCALE, MRUN_TIME_PM, "PM");
        int is_pm;

        if ((i = prefix_nocase(buf, pm)))
          is_pm = 1;
        else if ((i = prefix_nocase(buf, am)) || !*am) /* a locale without the words */
          is_pm = 0;
        else
          return NULL;
        if (tm->tm_hour > 12)
          return NULL;
        if (is_pm && tm->tm_hour != 12)
          tm->tm_hour += 12;
        else if (!is_pm && tm->tm_hour == 12)
          tm->tm_hour = 0;
        buf += i;
        break;
      }
      case 'A':
      case 'a':
        if ((i = match_name(&buf, MRUN_TIME_DAY, MRUN_TIME_ABDAY, day_full, day_abbr, 7)) < 0)
          return NULL;
        tm->tm_wday = i;
        st->flags |= F_WDAY;
        break;
      case 'U':
      case 'W':
        if ((i = digits(&buf, 2)) < 0 || i > 53)
          return NULL;
        st->week = i;
        st->day_offset = c == 'U' ? 0 : 1;
        break;
      case 'V':
        if ((i = digits(&buf, 2)) < 1 || i > 53)
          return NULL;
        break;
      case 'w':
        if (!is_digit((unsigned char)*buf) || *buf - '0' > 6)
          return NULL;
        tm->tm_wday = *buf++ - '0';
        st->flags |= F_WDAY;
        break;
      case 'u':
        if (!is_digit((unsigned char)*buf) || *buf < '1' || *buf > '7')
          return NULL;
        tm->tm_wday = (*buf++ - '0') % 7;
        st->flags |= F_WDAY;
        break;
      case 'd':
      case 'e':
        if (*buf == ' ')
          buf++;
        if (c == 'e' && *buf == ' ')
          buf++;
        if ((i = digits(&buf, 2)) < 0 || i > 31)
          return NULL;
        tm->tm_mday = i;
        st->flags |= F_MDAY;
        break;
      case 'B':
      case 'b':
      case 'h':
        if ((i = match_name(&buf, MRUN_TIME_MON, MRUN_TIME_ABMON, mon_full, mon_abbr, 12)) < 0)
          return NULL;
        tm->tm_mon = i;
        st->flags |= F_MONTH;
        break;
      case 'm':
        if ((i = digits(&buf, 2)) < 1 || i > 12)
          return NULL;
        tm->tm_mon = i - 1;
        st->flags |= F_MONTH;
        break;
      case 's': {
        char* end;
        long long n = strtoll(buf, &end, 10);
        time_t stamp = (time_t)n;
        struct tm my;

        if (end == buf || (long long)stamp != n || !localtime_r(&stamp, &my))
          return NULL;
        buf = end;
        *tm = my;
        st->flags |= F_YDAY | F_WDAY | F_MONTH | F_MDAY | F_YEAR;
        break;
      }
      case 'Y':
      case 'y': {
        if (!*buf || is_space((unsigned char)*buf))
          break;
        if (!signed_field(&buf, c == 'Y' ? 4 : 2, &i))
          return NULL;
        if (c == 'Y') {
          st->relyear = -1;
          tm->tm_year = i - 1900;
          st->century = -1;
        } else {
          st->relyear = i;
          tm->tm_year = i < 69 ? i + 100 : i;
        }
        st->flags |= F_YEAR;
        break;
      }
      case 'Z': {
        const char* cp = buf;
        char name[32];
        size_t k;

        while (*cp >= 'A' && *cp <= 'Z')
          cp++;
        if (cp != buf) {
          k = (size_t)(cp - buf);
          if (k >= sizeof name)
            return NULL;
          memcpy(name, buf, k);
          name[k] = 0;
          tzset();
          if (!strcmp(name, "GMT"))
            st->gmt = 1;
          else if (!strcmp(name, tzname[0]))
            tm->tm_isdst = 0;
          else if (!strcmp(name, tzname[1]))
            tm->tm_isdst = 1;
          else
            return NULL;
          buf = cp;
        }
        break;
      }
      case 'z': {
        int sign = 1, k;

        if (*buf != '+') {
          if (*buf != '-')
            return NULL;
          sign = -1;
        }
        buf++;
        for (i = 0, k = 4; k > 0; k--) {
          if (!is_digit((unsigned char)*buf))
            return NULL;
          i = i * 10 + (*buf++ - '0');
        }
        tm->tm_hour -= sign * (i / 100);
        tm->tm_min -= sign * (i % 100);
        st->gmt = 1;
        break;
      }
      default:
        return NULL;
    }
  }

  return buf;
}

char* strptime(const char* buf, const char* fmt, struct tm* tm) {
  struct state s = {0, 0, -1, -1, -1, -1}, *st = &s;
  int flags;

  buf = parse_tm(buf, fmt, tm, st);
  if (!buf)
    return NULL;

  if (st->relyear != -1 && st->century != -1)
    tm->tm_year = st->relyear + st->century * 100 - 1900;
  else if (st->century != -1 && !(st->flags & F_YEAR))
    tm->tm_year = st->century * 100 - 1900;
  if (st->century != -1)
    st->flags |= F_YEAR;
  flags = st->flags;

  if (!(flags & F_YDAY) && (flags & F_YEAR)) {
    if ((flags & (F_MONTH | F_MDAY)) == (F_MONTH | F_MDAY)) {
      tm->tm_yday = start_of_month[is_leap(tm->tm_year + 1900L)][tm->tm_mon] + (tm->tm_mday - 1);
      flags |= F_YDAY;
    } else if (st->day_offset != -1 && st->week != -1) {
      /* The weekday of the week %U (Sunday first) or %W (Monday first); the first day of that week without %w. */
      int jan1 = (int)(((days_from_civil(tm->tm_year + 1900L, 1, 1) % 7) + 11) % 7);

      if (!(flags & F_WDAY)) {
        tm->tm_wday = st->day_offset;
        flags |= F_WDAY;
      }

      tm->tm_yday = (7 - jan1 + st->day_offset) % 7 + (st->week - 1) * 7 + (tm->tm_wday - st->day_offset + 7) % 7;
      flags |= F_YDAY;
    }
  }

  if ((flags & (F_YEAR | F_YDAY)) == (F_YEAR | F_YDAY)) {
    int leap = is_leap(tm->tm_year + 1900L);

    if (!(flags & F_MONTH)) {
      for (tm->tm_mon = 0; tm->tm_mon < 12 && tm->tm_yday >= start_of_month[leap][tm->tm_mon + 1]; tm->tm_mon++)
        ;
      flags |= F_MONTH;
    }

    if (!(flags & F_MDAY)) {
      tm->tm_mday = tm->tm_yday - start_of_month[leap][tm->tm_mon] + 1;
      flags |= F_MDAY;
    }

    if (!(flags & F_WDAY)) {
      int64_t jan1 = days_from_civil(tm->tm_year + 1900L, 1, 1);

      tm->tm_wday = (int)(((jan1 + tm->tm_yday) % 7 + 11) % 7);
    }
  }

  if (st->gmt) {
    time_t t = timegm(tm);

    localtime_r(&t, tm);
  }

  return (char*)buf;
}
