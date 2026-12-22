/* strptime with the conversions of Darwin's strptime(3) and the names and formats of LC_TIME (libc/locale.c), those
   of C without a locale. */
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <emu-locale.h>

static const char* const month_names[12] = {"January", "February", "March",     "April",   "May",      "June",
                                            "July",    "August",   "September", "October", "November", "December"};
static const char* const day_names[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};

static int lower(int c) {
  return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int is_space(int c) {
  return c == ' ' || (c >= '\t' && c <= '\r');
}

/* A name or its first three letters, in any case; returns the index or -1 and advances *s. The full name wins. */
static int match_name(const char** s, const char* const* names, int count) {
  int i;

  for (i = 0; i < count; i++) {
    const char* n = names[i];
    size_t k = 0;

    while (n[k] && lower((unsigned char)(*s)[k]) == lower((unsigned char)n[k]))
      k++;

    if (n[k] == 0) {
      *s += k;
      return i;
    }
  }

  for (i = 0; i < count; i++) {
    const char* n = names[i];

    if (lower((unsigned char)(*s)[0]) == lower((unsigned char)n[0]) && lower((unsigned char)(*s)[1]) == lower((unsigned char)n[1]) &&
        lower((unsigned char)(*s)[2]) == lower((unsigned char)n[2])) {
      *s += 3;
      return i;
    }
  }

  return -1;
}

/* The bytes of NAME at the start of *s, ASCII letters in any case; advances *s. */
static int match_word(const char** s, const char* name) {
  size_t k = 0;

  while (name[k] && lower((unsigned char)(*s)[k]) == lower((unsigned char)name[k]))
    k++;

  if (name[k])
    return 0;
  *s += k;
  return 1;
}

/* A month or day name of the locale (full or short, from FULL and ABBR of LC_TIME), else of C (match_name). */
static int match_locale_name(const char** s, int full, int abbr, const char* const* c_names, int count) {
  int i;

  if (!emu_time_string(EMU_CURRENT_LOCALE, full, 0))
    return match_name(s, c_names, count);

  for (i = 0; i < count; i++)
    if (match_word(s, emu_time_string(EMU_CURRENT_LOCALE, full + i, "")))
      return i;

  for (i = 0; i < count; i++)
    if (match_word(s, emu_time_string(EMU_CURRENT_LOCALE, abbr + i, "")))
      return i;

  return -1;
}

/* Up to DIGITS digits with a value in LO..HI. */
static int read_number(const char** s, int digits, int lo, int hi, int* out) {
  int v = 0, n = 0;

  while (n < digits && **s >= '0' && **s <= '9') {
    v = v * 10 + (**s - '0');
    (*s)++;
    n++;
  }

  if (!n || v < lo || v > hi)
    return 0;
  *out = v;
  return 1;
}

static int leap(int y) {
  return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

static const int cum_days[2][13] = {{0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365},
                                    {0, 31, 60, 91, 121, 152, 182, 213, 244, 274, 305, 335, 366}};

/* Day of the week of the first of January of Y, 0 is Sunday. */
static int jan1_wday(int y) {
  int64_t d = 365LL * (y - 1970) + (y - 1969) / 4 - (y - 1901) / 100 + (y - 1601) / 400;

  return (int)((((d + 4) % 7) + 7) % 7);
}

struct state {
  int have_year, have_mon, have_mday, have_yday, have_wday, have_week; /* week: 1 %U, 2 %W */
  int century, have_century, yy, have_yy, week, hour12, ampm;
};

static const char* parse(const char* s, const char* f, struct tm* t, struct state* st);

static const char* sub(const char* s, const char* f, struct tm* t, struct state* st) {
  return s ? parse(s, f, t, st) : 0;
}

static const char* parse(const char* s, const char* f, struct tm* t, struct state* st) {
  int v;

  while (*f) {
    if (is_space((unsigned char)*f)) {
      while (is_space((unsigned char)*s))
        s++;
      f++;
      continue;
    }

    if (*f != '%') {
      if (*s++ != *f++)
        return 0;
      continue;
    }

    f++;

    if (*f == 'E' || *f == 'O')
      f++;

    switch (*f++) {
      case '%':
        if (*s++ != '%')
          return 0;
        break;
      case 'C':
        if (!read_number(&s, 2, 0, 99, &v))
          return 0;
        st->century = v;
        st->have_century = 1;
        break;
      case 'Y':
        if (!read_number(&s, 4, 0, 9999, &v))
          return 0;
        t->tm_year = v - 1900;
        st->have_year = 1;
        st->have_yy = st->have_century = 0;
        break;
      case 'y':
        if (!read_number(&s, 2, 0, 99, &v))
          return 0;
        st->yy = v;
        st->have_yy = 1;
        st->have_year = 1;
        break;
      case 'm':
        if (!read_number(&s, 2, 1, 12, &v))
          return 0;
        t->tm_mon = v - 1;
        st->have_mon = 1;
        break;
      case 'd':
      case 'e':
        while (is_space((unsigned char)*s))
          s++;
        if (!read_number(&s, 2, 1, 31, &v))
          return 0;
        t->tm_mday = v;
        st->have_mday = 1;
        break;
      case 'H':
      case 'k':
        while (is_space((unsigned char)*s))
          s++;
        if (!read_number(&s, 2, 0, 23, &t->tm_hour))
          return 0;
        break;
      case 'I':
      case 'l':
        while (is_space((unsigned char)*s))
          s++;
        if (!read_number(&s, 2, 1, 12, &v))
          return 0;
        st->hour12 = v;
        break;
      case 'M':
        if (!read_number(&s, 2, 0, 59, &t->tm_min))
          return 0;
        break;
      case 'S':
        if (!read_number(&s, 2, 0, 60, &t->tm_sec))
          return 0;
        break;
      case 'j':
        if (!read_number(&s, 3, 1, 366, &v))
          return 0;
        t->tm_yday = v - 1;
        st->have_yday = 1;
        break;
      case 'U':
      case 'W':
        if (!read_number(&s, 2, 0, 53, &v))
          return 0;
        st->week = v;
        st->have_week = f[-1] == 'U' ? 1 : 2;
        break;
      case 'V':
        if (!read_number(&s, 2, 1, 53, &v))
          return 0;
        break;
      case 'w':
        if (!read_number(&s, 1, 0, 6, &v))
          return 0;
        t->tm_wday = v;
        st->have_wday = 1;
        break;
      case 'u':
        if (!read_number(&s, 1, 1, 7, &v))
          return 0;
        t->tm_wday = v % 7;
        st->have_wday = 1;
        break;
      case 'b':
      case 'B':
      case 'h':
        if ((v = match_locale_name(&s, EMU_TIME_MON, EMU_TIME_ABMON, month_names, 12)) < 0)
          return 0;
        t->tm_mon = v;
        st->have_mon = 1;
        break;
      case 'a':
      case 'A':
        if ((v = match_locale_name(&s, EMU_TIME_DAY, EMU_TIME_ABDAY, day_names, 7)) < 0)
          return 0;
        t->tm_wday = v;
        st->have_wday = 1;
        break;
      case 'p':
        if (emu_time_string(EMU_CURRENT_LOCALE, EMU_TIME_PM, "PM")[0] && match_word(&s, emu_time_string(EMU_CURRENT_LOCALE, EMU_TIME_PM, "PM")))
          st->ampm = 2;
        else if (match_word(&s, emu_time_string(EMU_CURRENT_LOCALE, EMU_TIME_AM, "AM")))
          st->ampm = 1;
        else
          return 0;
        break;
      case 'n':
      case 't':
        while (is_space((unsigned char)*s))
          s++;
        break;
      case 'T':
        s = sub(s, "%H:%M:%S", t, st);
        if (!s)
          return 0;
        break;
      case 'R':
        s = sub(s, "%H:%M", t, st);
        if (!s)
          return 0;
        break;
      case 'r':
        s = sub(s, emu_time_string(EMU_CURRENT_LOCALE, EMU_TIME_AMPM, "%I:%M:%S %p"), t, st);
        if (!s)
          return 0;
        break;
      case 'D':
        s = sub(s, "%m/%d/%y", t, st);
        if (!s)
          return 0;
        break;
      case 'x':
        s = sub(s, emu_time_string(EMU_CURRENT_LOCALE, EMU_TIME_DATE, "%m/%d/%y"), t, st);
        if (!s)
          return 0;
        break;
      case 'X':
        s = sub(s, emu_time_string(EMU_CURRENT_LOCALE, EMU_TIME_X, "%H:%M:%S"), t, st);
        if (!s)
          return 0;
        break;
      case 'F':
        s = sub(s, "%Y-%m-%d", t, st);
        if (!s)
          return 0;
        break;
      case 'c':
        s = sub(s, emu_time_string(EMU_CURRENT_LOCALE, EMU_TIME_C, "%a %b %e %H:%M:%S %Y"), t, st);
        if (!s)
          return 0;
        break;
      case '+':
        s = sub(s, "%a %b %e %H:%M:%S %Z %Y", t, st);
        if (!s)
          return 0;
        break;
      case 's': {
        long long n = 0;
        int neg = 0, digits = 0;
        time_t stamp;

        if (*s == '-') {
          neg = 1;
          s++;
        }

        while (*s >= '0' && *s <= '9' && digits < 19) {
          n = n * 10 + (*s++ - '0');
          digits++;
        }

        if (!digits)
          return 0;
        stamp = (time_t)(neg ? -n : n);

        if ((long long)stamp != (neg ? -n : n) || !localtime_r(&stamp, t))
          return 0;
        st->have_year = st->have_mon = st->have_mday = st->have_yday = st->have_wday = 0;
        st->have_yy = st->have_century = st->have_week = 0;
        break;
      }
      case 'Z': {
        extern char* tzname[2];
        extern long timezone;
        int i;

        if ((s[0] == 'G' && s[1] == 'M' && s[2] == 'T') || (s[0] == 'U' && s[1] == 'T' && s[2] == 'C')) {
          s += 3;
          t->tm_isdst = 0;
          t->tm_gmtoff = 0;
          t->tm_zone = (char*)"UTC";
          break;
        }

        tzset();

        for (i = 0; i < 2; i++) {
          size_t n = strlen(tzname[i]);

          if (n && !strncmp(s, tzname[i], n)) {
            s += n;
            t->tm_isdst = i;
            t->tm_gmtoff = i ? -timezone + 3600 : -timezone;
            t->tm_zone = tzname[i];
            break;
          }
        }

        if (i == 2)
          return 0;
        break;
      }
      case 'z': {
        int sign = 1, hh, mm = 0;

        if (*s == 'Z') {
          s++;
          t->tm_gmtoff = 0;
          break;
        }

        if (*s == '-')
          sign = -1;
        else if (*s != '+')
          return 0;
        s++;

        if (!(s[0] >= '0' && s[0] <= '9' && s[1] >= '0' && s[1] <= '9') || !read_number(&s, 2, 0, 14, &hh))
          return 0;

        if (*s == ':')
          s++;

        if (*s >= '0' && *s <= '9' && !read_number(&s, 2, 0, 59, &mm))
          return 0;
        t->tm_gmtoff = sign * (hh * 3600L + mm * 60L);
        break;
      }
      default:
        return 0;
    }
  }

  return s;
}

char* strptime(const char* s, const char* f, struct tm* t) {
  struct state st;
  const char* e;

  memset(&st, 0, sizeof st);
  e = parse(s, f, t, &st);

  if (!e)
    return 0;

  if (st.hour12)
    t->tm_hour = st.hour12 % 12 + (st.ampm == 2 ? 12 : 0);
  else if (st.ampm && t->tm_hour < 12 && st.ampm == 2)
    t->tm_hour += 12;
  else if (st.ampm == 1 && t->tm_hour == 12)
    t->tm_hour = 0;

  if (st.have_yy) {
    int yy = st.yy;

    t->tm_year = st.have_century ? st.century * 100 + yy - 1900 : (yy < 69 ? yy + 100 : yy);
  } else if (st.have_century) {
    t->tm_year = st.century * 100 - 1900 + (t->tm_year + 1900) % 100;
  }

  {
    int year = t->tm_year + 1900, l = leap(year);

    if (st.have_yday && !st.have_mon && !st.have_mday) {
      int m = 0;

      while (m < 11 && t->tm_yday >= cum_days[l][m + 1])
        m++;
      t->tm_mon = m;
      t->tm_mday = t->tm_yday - cum_days[l][m] + 1;
      st.have_mon = st.have_mday = 1;
    } else if (st.have_week && st.have_wday && !st.have_yday && !(st.have_mon && st.have_mday)) {
      int first = jan1_wday(year);
      int wd = t->tm_wday, base = st.have_week == 2 ? (first + 6) % 7 : first; /* weekday index from the week start */
      int shift = st.have_week == 2 ? (wd + 6) % 7 : wd;
      int yday = (7 - base) % 7 + (st.week - 1) * 7 + shift;

      if (yday >= 0 && yday < 365 + l) {
        int m = 0;

        while (m < 11 && yday >= cum_days[l][m + 1])
          m++;
        t->tm_yday = yday;
        t->tm_mon = m;
        t->tm_mday = yday - cum_days[l][m] + 1;
        st.have_mon = st.have_mday = 1;
      }
    }

    if (st.have_year && st.have_mon && st.have_mday) {
      if (t->tm_mday <= cum_days[l][t->tm_mon + 1] - cum_days[l][t->tm_mon]) {
        t->tm_yday = cum_days[l][t->tm_mon] + t->tm_mday - 1;
        t->tm_wday = (jan1_wday(year) + t->tm_yday) % 7;
      }
    }
  }

  return (char*)e;
}
