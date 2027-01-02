/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Time conversion with time zones: gmtime, localtime, mktime, timegm, asctime, ctime, tzset, tzname, gettimeofday.
   The zone comes from TZ (a POSIX string, ":Area/City", "Area/City" or a file path) or else from /etc/localtime, as
   on Darwin: TZif files (versions 1 to 4) of /usr/share/zoneinfo and the POSIX rule string of their footer for the
   times after the last transition. Without a usable zone the local time is UTC. */
#include <mrun-fork.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

extern int mrun_clock_ns(int id, uint64_t* ns);

#ifndef CLOCK_MONOTONIC /* the iOS 4.2 SDK has no clock_settime and clockid_t */
typedef int clockid_t;
#endif

#define MAX_TRANS 2000
#define MAX_TYPES 256
#define MAX_CHARS 512
#define FILE_MAX 65536
#define ZONEINFO "/usr/share/zoneinfo/"

struct ttype {
  int32_t off; /* seconds east of UTC */
  uint8_t isdst;
  uint16_t abbr_pos;
};

/* The rule of a POSIX TZ string for one transition: Jn (1..365, no Feb 29), n (0..365) or Mm.w.d. */
struct rule {
  char kind; /* 'J', 'D' or 'M' */
  int a, b, c;
  int32_t time; /* seconds after local midnight, may be negative or above 24 hours */
};

struct posix {
  char std[24], dst[24];
  int32_t stdoff, dstoff; /* seconds east of UTC */
  int has_dst;
  struct rule start, end;
};

static struct {
  int64_t ats[MAX_TRANS];
  uint8_t types[MAX_TRANS];
  struct ttype tt[MAX_TYPES];
  char chars[MAX_CHARS + 1];
  int timecnt, typecnt, has_fb;
  struct posix fb;
} zone;

static volatile int tz_lock;
MRUN_FORK_LOCK(tz_lock, MRUN_RANK_OUTER);
static unsigned char file_buf[FILE_MAX];
static char cached_tz[256];
static int cached_set = -2; /* -2 nothing loaded, 0 TZ unset, 1 TZ set */

static char wild_abbr[] = "   "; /* what Darwin puts into an unused tzname[] */
char* tzname[2] = {(char*)"UTC", wild_abbr};
long timezone;
int daylight;
static int dst_offset; /* seconds east of UTC, of the last daylight saving type */

/* ---- calendar arithmetic ---- */

static int64_t floor_div(int64_t a, int64_t b) {
  int64_t q = a / b;

  return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q;
}

static int64_t days_from_civil(int64_t y, int m, int d) { /* m 1..12; days since 1970-01-01 */
  int64_t era, yoe, doy, doe;

  y -= m <= 2;
  era = floor_div(y, 400);
  yoe = y - era * 400;
  doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

static void civil_from_days(int64_t z, int64_t* y, int* m, int* d) {
  int64_t era, doe, yoe, doy, mp;

  z += 719468;
  era = floor_div(z, 146097);
  doe = z - era * 146097;
  yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  mp = (5 * doy + 2) / 153;
  *d = (int)(doy - (153 * mp + 2) / 5 + 1);
  *m = (int)(mp < 10 ? mp + 3 : mp - 9);
  *y = yoe + era * 400 + (*m <= 2);
}

static int is_leap(int64_t y) {
  return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

/* Breaks SECS (seconds since the epoch, local or UTC) down into the fields of *t. Returns 0, or -1 when the year does
   not fit in tm_year. */
static int fill_tm(int64_t secs, struct tm* t) {
  int64_t days = floor_div(secs, 86400), rem = secs - days * 86400, y;
  int m, d;

  civil_from_days(days, &y, &m, &d);

  if (y - 1900 > 2147483647LL || y - 1900 < -2147483647LL - 1)
    return -1;

  t->tm_sec = (int)(rem % 60);
  t->tm_min = (int)(rem / 60 % 60);
  t->tm_hour = (int)(rem / 3600);
  t->tm_mday = d;
  t->tm_mon = m - 1;
  t->tm_year = (int)(y - 1900);
  t->tm_wday = (int)(((days % 7) + 11) % 7); /* 1970-01-01 was a Thursday */
  t->tm_yday = (int)(days - days_from_civil(y, 1, 1));
  return 0;
}

/* ---- POSIX TZ strings ---- */

static int parse_name(const char** p, char* out) {
  const char* s = *p;
  int n = 0;

  if (*s == '<') {
    s++;
    while (*s && *s != '>' && n < 23)
      out[n++] = *s++;
    if (*s != '>')
      return 0;
    s++;
  } else {
    while (((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z')) && n < 23)
      out[n++] = *s++;
  }

  if (n < 3)
    return 0;
  out[n] = 0;
  *p = s;
  return 1;
}

static int parse_num(const char** p, int max_digits, int* v) {
  int n = 0, x = 0;

  while (n < max_digits && **p >= '0' && **p <= '9') {
    x = x * 10 + (**p - '0');
    (*p)++;
    n++;
  }

  *v = x;
  return n > 0;
}

/* [+-]hh[:mm[:ss]]; the result is in seconds. */
static int parse_time(const char** p, int max_hours, int32_t* out) {
  int sign = 1, h, m = 0, s = 0;

  if (**p == '-' || **p == '+') {
    if (**p == '-')
      sign = -1;
    (*p)++;
  }

  if (!parse_num(p, 3, &h) || h > max_hours)
    return 0;

  if (**p == ':') {
    (*p)++;
    if (!parse_num(p, 2, &m) || m > 59)
      return 0;
    if (**p == ':') {
      (*p)++;
      if (!parse_num(p, 2, &s) || s > 59)
        return 0;
    }
  }

  *out = sign * (h * 3600 + m * 60 + s);
  return 1;
}

static int parse_rule(const char** p, struct rule* r) {
  int v;

  r->time = 7200;

  if (**p == 'M') {
    (*p)++;
    r->kind = 'M';
    if (!parse_num(p, 2, &r->a) || r->a < 1 || r->a > 12 || *(*p)++ != '.')
      return 0;
    if (!parse_num(p, 1, &r->b) || r->b < 1 || r->b > 5 || *(*p)++ != '.')
      return 0;
    if (!parse_num(p, 1, &r->c) || r->c > 6)
      return 0;
  } else if (**p == 'J') {
    (*p)++;
    r->kind = 'J';
    if (!parse_num(p, 3, &v) || v < 1 || v > 365)
      return 0;
    r->a = v;
  } else {
    r->kind = 'D';
    if (!parse_num(p, 3, &v) || v > 365)
      return 0;
    r->a = v;
  }

  if (**p == '/') {
    (*p)++;
    if (!parse_time(p, 167, &r->time))
      return 0;
  }

  return 1;
}

/* std offset [dst [offset] [,start[/time],end[/time]]]. Offsets of the string are seconds west of UTC. */
static int parse_posix(const char* s, struct posix* z) {
  int32_t off;

  memset(z, 0, sizeof *z);

  if (!parse_name(&s, z->std) || !parse_time(&s, 24, &off))
    return 0;

  z->stdoff = -off;

  if (!*s)
    return 1;

  if (!parse_name(&s, z->dst))
    return 0;

  z->has_dst = 1;
  z->dstoff = z->stdoff + 3600;

  if (*s && *s != ',') {
    if (!parse_time(&s, 24, &off))
      return 0;
    z->dstoff = -off;
  }

  if (!*s)
    s = ",M3.2.0,M11.1.0"; /* the US rule, as in the tz code */

  if (*s++ != ',' || !parse_rule(&s, &z->start) || *s++ != ',' || !parse_rule(&s, &z->end) || *s)
    return 0;
  return 1;
}

/* The local time of the transition of RULE in YEAR as seconds since the epoch, taken as if the zone were UTC. */
static int64_t rule_time(const struct rule* r, int64_t year) {
  int64_t day;

  if (r->kind == 'M') {
    int64_t first = days_from_civil(year, r->a, 1);
    int wd = (int)(((first % 7) + 11) % 7), dim, d;
    static const unsigned char mdays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    dim = mdays[r->a - 1] + (r->a == 2 && is_leap(year));
    d = (r->c - wd + 7) % 7 + (r->b - 1) * 7;
    while (d >= dim)
      d -= 7;
    day = first + d;
  } else if (r->kind == 'J') {
    day = days_from_civil(year, 1, 1) + r->a - 1 + (is_leap(year) && r->a >= 60);
  } else {
    day = days_from_civil(year, 1, 1) + r->a;
  }

  return day * 86400 + r->time;
}

/* The offset, DST flag and abbreviation of the POSIX rule at UTC time T. */
static void posix_lookup(const struct posix* z, int64_t t, int32_t* off, int* isdst, const char** abbr) {
  int64_t y, ev_time[6], best = 0;
  int ev_dst[6], i, n = 0, m, d, have = 0, best_dst = 0;

  if (!z->has_dst) {
    *off = z->stdoff;
    *isdst = 0;
    *abbr = z->std;
    return;
  }

  civil_from_days(floor_div(t + z->stdoff, 86400), &y, &m, &d);

  for (i = -1; i <= 1; i++) {
    ev_time[n] = rule_time(&z->start, y + i) - z->stdoff;
    ev_dst[n++] = 1;
    ev_time[n] = rule_time(&z->end, y + i) - z->dstoff;
    ev_dst[n++] = 0;
  }

  for (i = 0; i < n; i++)
    if (ev_time[i] <= t && (!have || ev_time[i] >= best)) {
      best = ev_time[i];
      best_dst = ev_dst[i];
      have = 1;
    }

  *isdst = best_dst;
  *off = best_dst ? z->dstoff : z->stdoff;
  *abbr = best_dst ? z->dst : z->std;
}

/* ---- TZif files ---- */

static uint32_t be32(const unsigned char* p) {
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static int64_t be64(const unsigned char* p) {
  return (int64_t)((uint64_t)be32(p) << 32 | be32(p + 4));
}

struct tzhead {
  uint32_t isut, isstd, leap, time, type, chars;
};

static int read_head(const unsigned char* p, size_t n, struct tzhead* h, int* version) {
  if (n < 44 || memcmp(p, "TZif", 4))
    return 0;

  *version = p[4] ? p[4] - '0' : 1;
  h->isut = be32(p + 20);
  h->isstd = be32(p + 24);
  h->leap = be32(p + 28);
  h->time = be32(p + 32);
  h->type = be32(p + 36);
  h->chars = be32(p + 40);
  return h->time <= MAX_TRANS && h->type >= 1 && h->type <= MAX_TYPES && h->chars <= MAX_CHARS && h->isut <= h->type &&
         h->isstd <= h->type;
}

static size_t block_size(const struct tzhead* h, int tsize) {
  return (size_t)h->time * tsize + h->time + (size_t)h->type * 6 + h->chars + (size_t)h->leap * (tsize + 4) + h->isstd +
         h->isut;
}

/* The type like TYPE with the other DST flag; added if the zone has none. */
static uint8_t flipped_type(uint8_t type) {
  const struct ttype want = {zone.tt[type].off, !zone.tt[type].isdst, zone.tt[type].abbr_pos};
  int i;

  for (i = 0; i < zone.typecnt; i++)
    if (zone.tt[i].off == want.off && zone.tt[i].isdst == want.isdst && zone.tt[i].abbr_pos == want.abbr_pos)
      return (uint8_t)i;
  if (zone.typecnt == MAX_TYPES)
    return type;
  zone.tt[zone.typecnt] = want;
  return (uint8_t)zone.typecnt++;
}

/* The files of Linux say that Ireland (since 1971) and Morocco have daylight saving time in the winter or in Ramadan, one
   hour behind the standard time. Those of macOS have it the usual way round: change ours to that. */
static void turn_negative_dst(void) {
  static uint8_t types[MAX_TRANS]; /* under tz_lock */
  int i;

  memcpy(types, zone.types, (size_t)zone.timecnt);

  for (i = 1; i < zone.timecnt; i++) {
    const struct ttype *tp = &zone.tt[types[i]], *before = &zone.tt[types[i - 1]];

    if (!tp->isdst || before->isdst || tp->off >= before->off)
      continue;
    zone.types[i] = flipped_type(types[i]);
    if (zone.ats[i] - zone.ats[i - 1] < 365 * 86400)
      zone.types[i - 1] = flipped_type(types[i - 1]);
    if (i + 1 < zone.timecnt && !zone.tt[types[i + 1]].isdst && zone.tt[types[i + 1]].off > tp->off)
      zone.types[i + 1] = flipped_type(types[i + 1]);
  }

  if (zone.has_fb && zone.fb.has_dst && zone.fb.dstoff < zone.fb.stdoff) {
    const struct posix z = zone.fb;

    memcpy(zone.fb.std, z.dst, sizeof z.dst);
    memcpy(zone.fb.dst, z.std, sizeof z.std);
    zone.fb.stdoff = z.dstoff;
    zone.fb.dstoff = z.stdoff;
    zone.fb.start = z.end;
    zone.fb.end = z.start;
  }
}

static int parse_tzif(const unsigned char* buf, size_t n) {
  struct tzhead h;
  int version, tsize = 4;
  unsigned i;
  const unsigned char* p;

  if (!read_head(buf, n, &h, &version))
    return 0;

  p = buf + 44;

  if (version >= 2) { /* skip the 32-bit block */
    size_t skip = block_size(&h, 4);

    if (n < 44 + skip + 44)
      return 0;
    buf += 44 + skip;
    n -= 44 + skip;

    if (!read_head(buf, n, &h, &version))
      return 0;
    p = buf + 44;
    tsize = 8;
  }

  if (n < 44 + block_size(&h, tsize))
    return 0;

  zone.timecnt = (int)h.time;
  zone.typecnt = (int)h.type;

  for (i = 0; i < h.time; i++)
    zone.ats[i] = tsize == 8 ? be64(p + i * 8) : (int32_t)be32(p + i * 4);
  p += (size_t)h.time * tsize;

  for (i = 0; i < h.time; i++) {
    if (p[i] >= h.type)
      return 0;
    zone.types[i] = p[i];
  }
  p += h.time;

  for (i = 0; i < h.type; i++) {
    zone.tt[i].off = (int32_t)be32(p + i * 6);
    zone.tt[i].isdst = p[i * 6 + 4] != 0;
    zone.tt[i].abbr_pos = p[i * 6 + 5];

    if (p[i * 6 + 5] >= h.chars)
      return 0;
  }
  p += (size_t)h.type * 6;

  memcpy(zone.chars, p, h.chars);
  zone.chars[h.chars] = 0;
  p += h.chars + (size_t)h.leap * (tsize + 4) + h.isstd + h.isut;

  zone.has_fb = 0;

  if (tsize == 8) { /* the footer: "\n" POSIX string "\n" */
    size_t left = n - (size_t)(p - buf);

    if (left >= 2 && p[0] == '\n') {
      char s[64];
      size_t k = 0;

      while (1 + k < left && p[1 + k] != '\n' && k < sizeof s - 1) {
        s[k] = (char)p[1 + k];
        k++;
      }

      s[k] = 0;
      if (k && 1 + k < left && p[1 + k] == '\n' && parse_posix(s, &zone.fb))
        zone.has_fb = 1;
    }
  }

  turn_negative_dst();
  return 1;
}

static int load_file(const char* path) {
  int fd = open(path, O_RDONLY);
  size_t n = 0;
  long r;

  if (fd < 0)
    return 0;

  while (n < FILE_MAX && (r = read(fd, file_buf + n, FILE_MAX - n)) > 0)
    n += (size_t)r;

  close(fd);
  return n > 0 && n < FILE_MAX && parse_tzif(file_buf, n);
}

static void set_utc(void) {
  zone.timecnt = 0;
  zone.typecnt = 1;
  zone.tt[0].off = 0;
  zone.tt[0].isdst = 0;
  zone.tt[0].abbr_pos = 0;
  strcpy(zone.chars, "UTC");
  zone.has_fb = 0;
}

/* Sets tzname, timezone and daylight from the zone as the tz code of Darwin does: the abbreviations of the types, then
   those of the transitions (so the last ones win), and the offset of the last standard type. A POSIX rule has two. */
static void set_names(void) {
  int i;

  tzname[0] = tzname[1] = wild_abbr;
  daylight = 0;
  timezone = 0;
  dst_offset = 0;

  if (zone.has_fb && zone.timecnt == 0) {
    tzname[0] = zone.fb.std;
    if (zone.fb.has_dst)
      tzname[1] = zone.fb.dst;
    daylight = zone.fb.has_dst;
    timezone = -zone.fb.stdoff;
    dst_offset = zone.fb.has_dst ? zone.fb.dstoff : 0;
    return;
  }

  for (i = 0; i < zone.typecnt; i++) {
    const struct ttype* tp = &zone.tt[i];

    tzname[tp->isdst != 0] = zone.chars + tp->abbr_pos;
    if (tp->isdst) {
      daylight = 1;
      dst_offset = tp->off;
    }
    if (i == 0 || !tp->isdst)
      timezone = -tp->off;
  }

  for (i = 0; i < zone.timecnt; i++) {
    const struct ttype* tp = &zone.tt[zone.types[i]];

    tzname[tp->isdst != 0] = zone.chars + tp->abbr_pos;
    if (tp->isdst) {
      daylight = 1;
      dst_offset = tp->off;
    } else {
      timezone = -tp->off;
    }
  }
}

static void load_zone(const char* tz) {
  char path[sizeof ZONEINFO + 256];
  const char* name = tz;
  int ok = 0;

  zone.has_fb = 0;

  if (!tz) {
    ok = load_file("/etc/localtime");
  } else {
    if (*name == ':')
      name++;

    if (*name && strlen(name) < 256 && !strstr(name, "..")) {
      if (*name == '/')
        ok = load_file(name);
      else {
        strcpy(path, ZONEINFO);
        strcat(path, name);
        ok = load_file(path);
      }
    }

    if (!ok && tz[0] != ':' && *name && parse_posix(name, &zone.fb)) {
      zone.timecnt = 0;
      zone.typecnt = 1;
      zone.tt[0].off = zone.fb.stdoff;
      zone.tt[0].isdst = 0;
      zone.tt[0].abbr_pos = 0;
      strcpy(zone.chars, zone.fb.std);
      zone.has_fb = 1;

      if (zone.fb.has_dst) { /* for find_utc() */
        zone.typecnt = 2;
        zone.tt[1].off = zone.fb.dstoff;
        zone.tt[1].isdst = 1;
        zone.tt[1].abbr_pos = 0;
      }
      ok = 1;
    }
  }

  if (!ok)
    set_utc();

  set_names();

  if (tz && !*tz) /* TZ="" is UTC without an abbreviation in tzname */
    tzname[0] = wild_abbr;
}

/* Loads the zone again when TZ changed since the last call (or FORCE). The caller holds tz_lock. */
static void refresh(int force) {
  const char* tz = getenv("TZ");
  int set = tz != 0;

  if (!force && cached_set == set && (!set || (strlen(tz) < sizeof cached_tz && !strcmp(tz, cached_tz))))
    return;

  load_zone(tz);
  cached_set = set;

  if (set && strlen(tz) < sizeof cached_tz)
    strcpy(cached_tz, tz);
  else
    cached_set = -2; /* too long to compare: load again next time */
}

static void lock_zone(void) {
  mrun_lock(&tz_lock);
}

static void unlock_zone(void) {
  mrun_unlock(&tz_lock);
}

void tzset(void) {
  lock_zone();
  refresh(1);
  unlock_zone();
}

void tzsetwall(void) {
  lock_zone();
  load_zone(0);
  cached_set = -2;
  unlock_zone();
}

/* The offset, DST flag and abbreviation of the zone at UTC time T. The caller holds tz_lock. */
static void lookup(int64_t t, int32_t* off, int* isdst, const char** abbr) {
  const struct ttype* tp;
  int lo, hi, i;

  if (zone.timecnt == 0 || t < zone.ats[0]) {
    if (zone.timecnt == 0 && zone.has_fb) {
      posix_lookup(&zone.fb, t, off, isdst, abbr);
      return;
    }

    tp = &zone.tt[0];

    for (i = 0; i < zone.typecnt; i++) /* before the first transition: the first standard type */
      if (!zone.tt[i].isdst) {
        tp = &zone.tt[i];
        break;
      }
  } else {
    lo = 0;
    hi = zone.timecnt - 1; /* the last transition at or before t */

    while (lo < hi) {
      int mid = lo + (hi - lo + 1) / 2;

      if (zone.ats[mid] <= t)
        lo = mid;
      else
        hi = mid - 1;
    }

    if (lo == zone.timecnt - 1 && zone.has_fb) {
      posix_lookup(&zone.fb, t, off, isdst, abbr);
      return;
    }

    tp = &zone.tt[zone.types[lo]];
  }

  *off = tp->off;
  *isdst = tp->isdst;
  *abbr = zone.chars + tp->abbr_pos;
}

static int time_fits(int64_t t) {
  return sizeof(time_t) > 4 || (t >= INT32_MIN && t <= INT32_MAX);
}

/* ---- the C library functions ---- */

struct tm* gmtime_r(const time_t* stamp, struct tm* t) {
  memset(t, 0, sizeof *t);

  if (fill_tm(*stamp, t)) {
    errno = EOVERFLOW;
    return NULL;
  }

  t->tm_zone = (char*)"UTC";
  return t;
}

struct tm* gmtime(const time_t* stamp) {
  static struct tm result;

  return gmtime_r(stamp, &result);
}

struct tm* localtime_r(const time_t* stamp, struct tm* t) {
  int64_t s = *stamp;
  int32_t off;
  int isdst;
  const char* abbr;

  lock_zone();
  refresh(0);
  lookup(s, &off, &isdst, &abbr);
  memset(t, 0, sizeof *t);

  if (fill_tm(s + off, t)) {
    unlock_zone();
    errno = EOVERFLOW;
    return NULL;
  }

  t->tm_isdst = isdst;
  t->tm_gmtoff = off;
  t->tm_zone = (char*)abbr;
  unlock_zone();
  return t;
}

struct tm* localtime(const time_t* stamp) {
  static struct tm result;

  return localtime_r(stamp, &result);
}

/* Seconds since the epoch of the fields of *t, normalized: out of range fields carry into the next ones. Returns 0
   for fields before 1899-12-31 23:59:59, for which Darwin's mktime and timegm fail. */
static int local_seconds(const struct tm* t, int64_t* out) {
  int64_t year = t->tm_year + 1900LL, mon = t->tm_mon;

  year += floor_div(mon, 12);
  mon -= floor_div(mon, 12) * 12;

  *out = days_from_civil(year, (int)mon + 1, 1) * 86400 + ((int64_t)t->tm_mday - 1) * 86400 + (int64_t)t->tm_hour * 3600 +
         (int64_t)t->tm_min * 60 + t->tm_sec;
  return *out >= -2208988801LL;
}

/* The search of the tz code (time2): the UTC time whose local time is L seconds. HINT is tm_isdst: 0 and 1 ask for
   standard and for daylight saving time, below 0 takes what is in effect. Of two such times the binary search picks the
   same one as on Darwin, because it has the same bounds. Returns 0 if there is none. */
static int find_utc(int64_t l, int hint, int64_t* out) {
  const int64_t limit = (int64_t)1 << 62;
  int64_t lo = sizeof(time_t) > 4 ? INT64_MIN : INT32_MIN, hi = sizeof(time_t) > 4 ? INT64_MAX : INT32_MAX, t;
  int32_t off;
  int isdst, i, j;
  const char* abbr;

  for (;;) {
    int dir;

    t = lo / 2 + hi / 2;

    if (t < lo)
      t = lo;
    else if (t > hi)
      t = hi;

    if (t > limit || t < -limit) {
      dir = t > 0 ? 1 : -1;
    } else {
      lookup(t, &off, &isdst, &abbr);
      dir = t + off > l ? 1 : t + off < l ? -1 : 0;
    }

    if (!dir)
      break;

    if (t == lo) {
      if (t == INT64_MAX)
        return 0;
      t++;
      lo++;
    } else if (t == hi) {
      if (t == INT64_MIN)
        return 0;
      t--;
      hi--;
    }

    if (lo > hi)
      return 0;
    if (dir > 0)
      hi = t;
    else
      lo = t;
  }

  if (hint < 0 || hint == isdst) {
    *out = t;
    return 1;
  }

  /* The right time of the wrong kind: another type of the zone may give it, as in the hour that occurs twice. */
  for (i = zone.typecnt - 1; i >= 0; i--) {
    if (zone.tt[i].isdst != hint)
      continue;

    for (j = zone.typecnt - 1; j >= 0; j--) {
      int64_t other = t + zone.tt[j].off - zone.tt[i].off;

      if (zone.tt[j].isdst == hint)
        continue;
      lookup(other, &off, &isdst, &abbr);
      if (other + off == l && isdst == hint) {
        *out = other;
        return 1;
      }
    }
  }

  return 0;
}

/* The UTC time of *t (time1 of the tz code), L is its local_seconds(). Returns 0 if the zone has no such time: a time
   that a change skips with tm_isdst < 0 is taken as standard time, and with the wrong tm_isdst it is moved by the
   difference between the two kinds. */
static int local_to_utc(const struct tm* t, int64_t l, int64_t* out) {
  int hint = t->tm_isdst > 1 ? 1 : t->tm_isdst, n = 0, i, j;
  unsigned char types[MAX_TYPES], seen[MAX_TYPES] = {0};
  int64_t extra = 0;

  if (t->tm_sec < 0 || t->tm_sec > 59) { /* added after the search */
    extra = t->tm_sec;
    l -= extra;
  }

  if (find_utc(l, hint, out)) {
    *out += extra;
    return 1;
  }

  if (hint < 0)
    hint = 0;

  for (i = 0; i < zone.typecnt && zone.tt[i].isdst != hint; i++)
    ;

  if (i == zone.typecnt) { /* a hint without a meaning in this zone; TZ="" fails, as on Darwin */
    if ((cached_set == 1 && !*cached_tz) || !find_utc(l, -1, out))
      return 0;
    *out += extra;
    return 1;
  }

  /* The types in use, the latest first. */
  for (i = zone.timecnt - 1; i >= 0; i--)
    if (!seen[zone.types[i]]) {
      seen[zone.types[i]] = 1;
      types[n++] = zone.types[i];
    }

  if (!zone.timecnt)
    for (i = 0; i < zone.typecnt; i++)
      types[n++] = (unsigned char)i;

  for (i = 0; i < n; i++) {
    const struct ttype* same = &zone.tt[types[i]];

    if (same->isdst != hint)
      continue;

    for (j = 0; j < n; j++) {
      const struct ttype* other = &zone.tt[types[j]];

      if (other->isdst != hint && find_utc(l + other->off - same->off, !hint, out)) {
        *out += extra;
        return 1;
      }
    }
  }

  return 0;
}

time_t mktime(struct tm* t) {
  int64_t l, tt;
  int found;

  if (!local_seconds(t, &l))
    return (time_t)-1;

  lock_zone();
  refresh(0);
  found = local_to_utc(t, l, &tt);
  unlock_zone();

  if (!found)
    return (time_t)-1;

  if (!time_fits(tt)) {
    errno = EOVERFLOW;
    return (time_t)-1;
  }

  {
    time_t result = (time_t)tt;
    struct tm out;

    if (!localtime_r(&result, &out)) {
      errno = EOVERFLOW;
      return (time_t)-1;
    }

    *t = out;
    return result;
  }
}

time_t timelocal(struct tm* const t) {
  t->tm_isdst = -1;
  return mktime(t);
}

time_t timegm(struct tm* t) {
  int64_t l;
  struct tm out;

  if (!local_seconds(t, &l))
    return (time_t)-1;

  if (!time_fits(l)) {
    errno = EOVERFLOW;
    return (time_t)-1;
  }

  memset(&out, 0, sizeof out);

  if (fill_tm(l, &out)) {
    errno = EOVERFLOW;
    return (time_t)-1;
  }

  out.tm_zone = (char*)"UTC";
  *t = out;
  return (time_t)l;
}

time_t time2posix(time_t t) {
  return t;
}

time_t posix2time(time_t t) {
  return t;
}

double difftime(time_t a, time_t b) {
  return (double)a - (double)b;
}

/* The text of asctime, as Darwin formats it: ??? for a day or month out of range, and four spaces before a year of
   more than four characters. */
#define ASCTIME_MAX 96

static void format_asctime(const struct tm* t, char text[ASCTIME_MAX]) {
  static const char day[7][4] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  static const char mon[12][4] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  char year[24];

  snprintf(year, sizeof year, "%04lld", t->tm_year + 1900LL);
  snprintf(text, ASCTIME_MAX, "%.3s %.3s%3d %.2d:%.2d:%.2d %s%s\n", (unsigned)t->tm_wday < 7 ? day[t->tm_wday] : "???",
           (unsigned)t->tm_mon < 12 ? mon[t->tm_mon] : "???", t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec,
           strlen(year) > 4 ? "    " : "", year);
}

/* The buffer of the caller has 26 bytes: longer text fails. asctime and ctime return it. */
char* asctime_r(const struct tm* t, char* buf) {
  char text[ASCTIME_MAX];

  format_asctime(t, text);

  if (strlen(text) > 25) {
    errno = EOVERFLOW;
    return NULL;
  }

  return strcpy(buf, text);
}

char* asctime(const struct tm* t) {
  static char buf[ASCTIME_MAX];

  format_asctime(t, buf);
  return buf;
}

char* ctime_r(const time_t* stamp, char* buf) {
  struct tm t;

  if (!localtime_r(stamp, &t))
    return NULL;
  return asctime_r(&t, buf);
}

char* ctime(const time_t* stamp) {
  struct tm t;

  return localtime_r(stamp, &t) ? asctime(&t) : NULL;
}

/* Darwin's kernel zone is 0 unless settimeofday set it. */
int gettimeofday(struct timeval* tv, void* zone_arg) {
  uint64_t ns = 0;

  if (zone_arg) {
    int* z = (int*)zone_arg; /* struct timezone: tz_minuteswest, tz_dsttime */

    z[0] = 0;
    z[1] = 0;
  }

  if (!tv)
    return 0;

  mrun_clock_ns(0, &ns);
  tv->tv_sec = (long)(ns / 1000000000u);
  tv->tv_usec = (int)(ns % 1000000000u / 1000);
  return 0;
}

/* TIME_UTC (1) is the only time base. */
int timespec_get(struct timespec* ts, int base) {
  uint64_t ns = 0;

  if (base != 1 || mrun_clock_ns(0, &ns))
    return 0;
  ts->tv_sec = (time_t)(ns / 1000000000u);
  ts->tv_nsec = (long)(ns % 1000000000u);
  return base;
}

/* The program may not set the clock of the host. */
int clock_settime(clockid_t clock, const struct timespec* ts) {
  (void)clock;
  (void)ts;
  errno = EPERM;
  return -1;
}

int settimeofday(const struct timeval* tv, const struct timezone* tz) {
  (void)tv;
  (void)tz;
  errno = EPERM;
  return -1;
}

/* The offset that strftime prints for %z. As on Darwin it is that of the zone today, not the one at the time of *t. */
int mrun_tm_utc_offset(const struct tm* t) {
  int off;

  lock_zone();
  refresh(0);
  off = t->tm_isdst ? dst_offset : -(int)timezone;
  unlock_zone();
  return off;
}
