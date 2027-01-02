/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* strftime with the names and formats of LC_TIME (libc/locale/locale.c), those of C without a locale, and the modifiers, flags
   and unknown conversions of Darwin's: an unknown conversion character is printed without the percent sign. %z is the
   offset of the local zone for tm_isdst, not tm_gmtoff. %Z prints tm_zone, or without one, as the BSD libc of Darwin,
   tzname of the local zone (libc/time/time-zone.c) for tm_isdst. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <string.h>
#include <time.h>
#include <mrun-locale.h>

extern int mrun_tm_utc_offset(const struct tm* t); /* time-zone.c */

static const char* const day_name[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char* const mon_name[12] = {"January", "February", "March",     "April",   "May",      "June",
                                         "July",    "August",   "September", "October", "November", "December"};

struct out {
  char* p;
  size_t left; /* characters that still fit, without the NUL */
  int overflow;
  const void* loc;
  char flag; /* of the conversion: '-' no padding, '_' blanks, '0' zeros; 0 none */
};

static void put(struct out* o, const char* s, size_t n) {
  if (n > o->left) {
    o->overflow = 1;
    return;
  }

  memcpy(o->p, s, n);
  o->p += n;
  o->left -= n;
}

static void put_string(struct out* o, const char* s) {
  put(o, s, strlen(s));
}

/* Name I of COUNT: the locale's (FIRST + I of LC_TIME), or the C name or its first three letters; OTHER if there is
   none. */
static void put_name(struct out* o, int i, int count, int first, const char* const* c_names, int abbreviated,
                     const char* other) {
  if ((unsigned)i >= (unsigned)count) {
    put_string(o, other);
    return;
  }

  const char* s = mrun_time_string(o->loc, first + i, 0);

  if (s)
    put_string(o, s);
  else
    put(o, c_names[i], abbreviated ? 3 : strlen(c_names[i]));
}

/* pad is '0' or ' ', unless a flag of the conversion replaces it. */
static void put_num(struct out* o, long long v, int width, char pad) {
  char buf[32];

  if (o->flag == '-')
    width = 1;
  else if (o->flag)
    pad = o->flag == '_' ? ' ' : '0';

  int n = snprintf(buf, sizeof buf, pad == ' ' ? "%*lld" : "%0*lld", width, v);

  put(o, buf, (size_t)n);
}

static int is_leap(int64_t y) {
  return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0);
}

/* The year as tzcode prints it: the century (TOP) and the two last digits (LOW), each with two digits. The flags of a
   conversion do not apply to it. */
static void put_year(struct out* o, int64_t a, int top, int low) {
  int64_t lead = a / 100, trail = a % 100;
  char buf[24];

  if (trail < 0 && lead > 0) {
    trail += 100;
    lead--;
  } else if (lead < 0 && trail > 0) {
    trail -= 100;
    lead++;
  }

  if (top) {
    if (lead == 0 && trail < 0) {
      put_string(o, "-0");
    } else {
      snprintf(buf, sizeof buf, "%02lld", (long long)lead);
      put_string(o, buf);
    }
  }

  if (low) {
    snprintf(buf, sizeof buf, "%02lld", (long long)(trail < 0 ? -trail : trail));
    put_string(o, buf);
  }
}

/* The ISO 8601 week number, and the year that the week belongs to (the loop of tzcode). */
static int iso_week(const struct tm* t, int64_t* year) {
  int64_t y = (int64_t)t->tm_year + 1900;
  int yday = t->tm_yday, wday = t->tm_wday;

  for (;;) {
    int len = 365 + is_leap(y), bot = ((yday + 11 - wday) % 7) - 3, top = bot - (len % 7);

    if (top < -3)
      top += 7;
    top += len;

    if (yday >= top) {
      *year = y + 1;
      return 1;
    }

    if (yday >= bot) {
      *year = y;
      return 1 + (yday - bot) / 7;
    }

    y--;
    yday += 365 + is_leap(y);
  }
}

static void format(struct out* o, const char* f, const struct tm* t);

static void conversion(struct out* o, char c, const struct tm* t) {
  int64_t year = (int64_t)t->tm_year + 1900;
  int hour12 = t->tm_hour % 12 ? t->tm_hour % 12 : 12;

  switch (c) {
    case 'a': put_name(o, t->tm_wday, 7, MRUN_TIME_ABDAY, day_name, 1, "?"); break;
    case 'A': put_name(o, t->tm_wday, 7, MRUN_TIME_DAY, day_name, 0, "?"); break;
    case 'b':
    case 'h': put_name(o, t->tm_mon, 12, MRUN_TIME_ABMON, mon_name, 1, "?"); break;
    case 'B': put_name(o, t->tm_mon, 12, MRUN_TIME_MON, mon_name, 0, "?"); break;
    case 'c': format(o, mrun_time_string(o->loc, MRUN_TIME_C, "%a %b %e %H:%M:%S %Y"), t); break;
    case 'C': put_year(o, year, 1, 0); break;
    case 'd': put_num(o, t->tm_mday, 2, '0'); break;
    case 'D': format(o, "%m/%d/%y", t); break;
    case 'e': put_num(o, t->tm_mday, 2, ' '); break;
    case 'F': format(o, "%Y-%m-%d", t); break;
    case 'g':
    case 'G': {
      int64_t y;

      iso_week(t, &y);
      put_year(o, y, c == 'G', 1);
    } break;
    case 'H': put_num(o, t->tm_hour, 2, '0'); break;
    case 'I': put_num(o, hour12, 2, '0'); break;
    case 'j': put_num(o, t->tm_yday + 1, 3, '0'); break;
    case 'k': put_num(o, t->tm_hour, 2, ' '); break;
    case 'l': put_num(o, hour12, 2, ' '); break;
    case 'm': put_num(o, t->tm_mon + 1, 2, '0'); break;
    case 'M': put_num(o, t->tm_min, 2, '0'); break;
    case 'n': put(o, "\n", 1); break;
    case 'p':
      put_string(o, t->tm_hour < 12 ? mrun_time_string(o->loc, MRUN_TIME_AM, "AM") : mrun_time_string(o->loc, MRUN_TIME_PM, "PM"));
      break;
    case 'r': format(o, mrun_time_string(o->loc, MRUN_TIME_AMPM, "%I:%M:%S %p"), t); break;
    case 'R': format(o, "%H:%M", t); break;
    case 's': {
      struct tm copy = *t;

      put_num(o, (long long)mktime(&copy), 1, '0');
    } break;
    case 'S': put_num(o, t->tm_sec, 2, '0'); break;
    case 't': put(o, "\t", 1); break;
    case 'T': format(o, "%H:%M:%S", t); break;
    case 'X': format(o, mrun_time_string(o->loc, MRUN_TIME_X, "%H:%M:%S"), t); break;
    case 'u': put_num(o, t->tm_wday ? t->tm_wday : 7, 1, '0'); break;
    case 'U': put_num(o, (t->tm_yday + 7 - t->tm_wday) / 7, 2, '0'); break;
    case 'V': {
      int64_t y;

      put_num(o, iso_week(t, &y), 2, '0');
    } break;
    case 'v': format(o, "%e-%b-%Y", t); break;
    case 'w': put_num(o, t->tm_wday, 1, '0'); break;
    case 'W': put_num(o, (t->tm_yday + 7 - (t->tm_wday ? t->tm_wday - 1 : 6)) / 7, 2, '0'); break;
    case 'x': format(o, mrun_time_string(o->loc, MRUN_TIME_DATE, "%m/%d/%y"), t); break;
    case 'y': put_year(o, year, 0, 1); break;
    case 'Y': put_year(o, year, 1, 1); break;
    case 'z': {
      if (t->tm_isdst < 0)
        break;

      int off = mrun_tm_utc_offset(t);
      char sign = off < 0 ? '-' : '+';

      if (off < 0)
        off = -off;
      put(o, &sign, 1);
      put_num(o, off / 3600 * 100 + off % 3600 / 60, 4, '0');
    } break;
    case 'Z': {
      const char* z = t->tm_zone;

      if (!z && t->tm_isdst >= 0) {
        tzset();
        z = tzname[t->tm_isdst != 0];
      }
      if (z)
        put(o, z, strlen(z));
    } break;
    case '+': format(o, "%a %b %e %H:%M:%S %Z %Y", t); break; /* the date_fmt of the C locale */
    case '%': put(o, "%", 1); break;
    default: put(o, &c, 1); /* an unknown conversion gives its character */
  }
}

static void format(struct out* o, const char* f, const struct tm* t) {
  for (; *f && !o->overflow; f++) {
    if (*f != '%' || !f[1]) {
      put(o, f, 1);
      continue;
    }

    f++;
    o->flag = 0;

    /* One flag and one of the modifiers E and O, which select alternative representations that the data do not have,
       in any order. A second one is printed as an unknown conversion. */
    for (int modified = 0; f[1]; f++) {
      if ((*f == 'E' || *f == 'O') && !modified)
        modified = 1;
      else if ((*f == '-' || *f == '_' || *f == '0') && !o->flag)
        o->flag = *f;
      else
        break;
    }

    conversion(o, *f, t);
  }
}

static size_t format_locale(char* buf, size_t size, const char* f, const struct tm* t, const void* loc) {
  struct out o = {buf, size ? size - 1 : 0, 0, loc};

  if (!size)
    return 0;

  format(&o, f, t);

  if (o.overflow) { /* the result does not fit: the contents are unspecified, the NUL keeps the string valid */
    *buf = 0;
    return 0;
  }

  *o.p = 0;
  return (size_t)(o.p - buf);
}

size_t strftime(char* buf, size_t size, const char* f, const struct tm* t) {
  return format_locale(buf, size, f, t, MRUN_CURRENT_LOCALE);
}

size_t strftime_l(char* buf, size_t size, const char* f, const struct tm* t, void* loc) {
  return format_locale(buf, size, f, t, loc);
}

/* wcsftime is strftime in the multibyte encoding of the current locale. */
size_t wcsftime(wchar_t* buf, size_t size, const wchar_t* f, const struct tm* t) {
  size_t flen = wcstombs(0, f, 0);
  size_t result = 0;

  if (!size || flen == (size_t)-1)
    return 0;

  char* mf = malloc(flen + 1);
  size_t room = size * 4 + 1; /* no character is longer than 4 bytes */
  char* mb = malloc(room);

  if (mf && mb) {
    wcstombs(mf, f, flen + 1);

    if (strftime(mb, room, mf, t) || !*mf) {
      size_t n = mbstowcs(0, mb, 0);

      if (n != (size_t)-1 && n < size)
        result = mbstowcs(buf, mb, size);
    }
  }

  if (!result)
    *buf = 0;

  free(mf);
  free(mb);
  return result;
}
