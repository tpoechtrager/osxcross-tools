/* strftime for the C locale. %z prints tm_gmtoff. %Z prints tm_zone, or without one, as the BSD libc of Darwin,
   tzname of the local zone (libc/time-zone.c) for tm_isdst. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static const char* const day_name[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char* const mon_name[12] = {"January", "February", "March",     "April",   "May",      "June",
                                         "July",    "August",   "September", "October", "November", "December"};

struct out {
  char* p;
  size_t left; /* characters that still fit, without the NUL */
  int overflow;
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

/* The first three letters of a name (an abbreviation) or all of it. */
static void put_name(struct out* o, const char* name, int abbreviated) {
  put(o, name, abbreviated ? 3 : strlen(name));
}

/* pad is '0' or ' '. */
static void put_num(struct out* o, long v, int width, char pad) {
  char buf[32];
  int n = snprintf(buf, sizeof buf, pad == ' ' ? "%*ld" : "%0*ld", width, v);

  put(o, buf, (size_t)n);
}

static int is_leap(long y) {
  return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0);
}

/* The ISO 8601 week number, and the year that the week belongs to. */
static int iso_week(const struct tm* t, long* year) {
  long y = t->tm_year + 1900L;
  int monday_based = (t->tm_wday + 6) % 7;
  int week = (t->tm_yday - monday_based + 10) / 7;

  if (week < 1) {
    y--;
    week = (t->tm_yday + (is_leap(y) ? 366 : 365) - monday_based + 10) / 7;
  } else if (week == 53 && t->tm_yday - monday_based + 3 >= (is_leap(y) ? 366 : 365)) {
    week = 1; /* the Thursday of this week is in the next year */
    y++;
  }

  *year = y;
  return week;
}

static void format(struct out* o, const char* f, const struct tm* t);

static void conversion(struct out* o, char c, const struct tm* t) {
  long year = t->tm_year + 1900L;
  int hour12 = t->tm_hour % 12 ? t->tm_hour % 12 : 12;

  switch (c) {
    case 'a': put_name(o, (unsigned)t->tm_wday < 7 ? day_name[t->tm_wday] : "???", 1); break;
    case 'A': put_name(o, (unsigned)t->tm_wday < 7 ? day_name[t->tm_wday] : "?", 0); break;
    case 'b':
    case 'h': put_name(o, (unsigned)t->tm_mon < 12 ? mon_name[t->tm_mon] : "???", 1); break;
    case 'B': put_name(o, (unsigned)t->tm_mon < 12 ? mon_name[t->tm_mon] : "?", 0); break;
    case 'c': format(o, "%a %b %e %H:%M:%S %Y", t); break;
    case 'C': put_num(o, year / 100, 2, '0'); break;
    case 'd': put_num(o, t->tm_mday, 2, '0'); break;
    case 'D': format(o, "%m/%d/%y", t); break;
    case 'e': put_num(o, t->tm_mday, 2, ' '); break;
    case 'F': format(o, "%Y-%m-%d", t); break;
    case 'g': {
      long y;

      iso_week(t, &y);
      put_num(o, y % 100, 2, '0');
    } break;
    case 'G': {
      long y;

      iso_week(t, &y);
      put_num(o, y, 1, '0');
    } break;
    case 'H': put_num(o, t->tm_hour, 2, '0'); break;
    case 'I': put_num(o, hour12, 2, '0'); break;
    case 'j': put_num(o, t->tm_yday + 1, 3, '0'); break;
    case 'k': put_num(o, t->tm_hour, 2, ' '); break;
    case 'l': put_num(o, hour12, 2, ' '); break;
    case 'm': put_num(o, t->tm_mon + 1, 2, '0'); break;
    case 'M': put_num(o, t->tm_min, 2, '0'); break;
    case 'n': put(o, "\n", 1); break;
    case 'p': put(o, t->tm_hour < 12 ? "AM" : "PM", 2); break;
    case 'r': format(o, "%I:%M:%S %p", t); break;
    case 'R': format(o, "%H:%M", t); break;
    case 's': {
      struct tm copy = *t;

      put_num(o, (long)mktime(&copy), 1, '0');
    } break;
    case 'S': put_num(o, t->tm_sec, 2, '0'); break;
    case 't': put(o, "\t", 1); break;
    case 'T':
    case 'X': format(o, "%H:%M:%S", t); break;
    case 'u': put_num(o, t->tm_wday ? t->tm_wday : 7, 1, '0'); break;
    case 'U': put_num(o, (t->tm_yday + 7 - t->tm_wday) / 7, 2, '0'); break;
    case 'V': {
      long y;

      put_num(o, iso_week(t, &y), 2, '0');
    } break;
    case 'w': put_num(o, t->tm_wday, 1, '0'); break;
    case 'W': put_num(o, (t->tm_yday + 7 - (t->tm_wday + 6) % 7) / 7, 2, '0'); break;
    case 'x': format(o, "%m/%d/%y", t); break;
    case 'y': put_num(o, year % 100, 2, '0'); break;
    case 'Y': put_num(o, year, 1, '0'); break;
    case 'z': {
      long off = t->tm_gmtoff;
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
    case '%': put(o, "%", 1); break;
    default: { /* an unknown conversion is copied */
      char s[2] = {'%', c};

      put(o, s, 2);
    }
  }
}

static void format(struct out* o, const char* f, const struct tm* t) {
  for (; *f && !o->overflow; f++) {
    if (*f != '%' || !f[1]) {
      put(o, f, 1);
      continue;
    }

    f++;

    /* The modifiers E and O select alternative representations, which the C locale does not have. */
    if ((*f == 'E' || *f == 'O') && f[1])
      f++;

    conversion(o, *f, t);
  }
}

size_t strftime(char* buf, size_t size, const char* f, const struct tm* t) {
  struct out o = {buf, size ? size - 1 : 0, 0};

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
