/* The *_l variants of <xlocale.h> that take a locale: each one calls its function with LOC as the locale of the
   thread. As on Darwin, a null LOC is the C locale and LC_GLOBAL_LOCALE the global one. */
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <wchar.h>

extern void* uselocale(void*);
extern void* newlocale(int, const char*, void*);
extern int __tolower_l(int, void*);
extern int __toupper_l(int, void*);

static void* c_locale;

static void* enter(void* loc) {
  if (!loc) {
    if (!c_locale)
      c_locale = newlocale(0x3f /* LC_ALL_MASK */, "C", 0);
    loc = c_locale;
  }
  return uselocale(loc);
}

#define WITH(loc, expr)                                                                                                \
  do {                                                                                                                 \
    void* old_ = enter(loc);                                                                                           \
    __typeof__(expr) r_ = (expr);                                                                                      \
    uselocale(old_);                                                                                                   \
    return r_;                                                                                                         \
  } while (0)

int vfprintf_l(FILE* f, void* loc, const char* fmt, va_list ap) {
  WITH(loc, vfprintf(f, fmt, ap));
}

int vprintf_l(void* loc, const char* fmt, va_list ap) {
  WITH(loc, vprintf(fmt, ap));
}

int vsprintf_l(char* s, void* loc, const char* fmt, va_list ap) {
  WITH(loc, vsprintf(s, fmt, ap));
}

int vsnprintf_l(char* s, size_t n, void* loc, const char* fmt, va_list ap) {
  WITH(loc, vsnprintf(s, n, fmt, ap));
}

int vasprintf_l(char** out, void* loc, const char* fmt, va_list ap) {
  WITH(loc, vasprintf(out, fmt, ap));
}

extern int vdprintf(int, const char*, va_list); /* the iPhoneOS 4.2 SDK does not declare it */

int vdprintf_l(int fd, void* loc, const char* fmt, va_list ap) {
  WITH(loc, vdprintf(fd, fmt, ap));
}

int fprintf_l(FILE* f, void* loc, const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  int r = vfprintf_l(f, loc, fmt, ap);
  va_end(ap);
  return r;
}

int printf_l(void* loc, const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  int r = vprintf_l(loc, fmt, ap);
  va_end(ap);
  return r;
}

int sprintf_l(char* s, void* loc, const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  int r = vsprintf_l(s, loc, fmt, ap);
  va_end(ap);
  return r;
}

int dprintf_l(int fd, void* loc, const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  int r = vdprintf_l(fd, loc, fmt, ap);
  va_end(ap);
  return r;
}

int vfscanf_l(FILE* f, void* loc, const char* fmt, va_list ap) {
  WITH(loc, vfscanf(f, fmt, ap));
}

int vscanf_l(void* loc, const char* fmt, va_list ap) {
  WITH(loc, vscanf(fmt, ap));
}

int vsscanf_l(const char* s, void* loc, const char* fmt, va_list ap) {
  WITH(loc, vsscanf(s, fmt, ap));
}

int fscanf_l(FILE* f, void* loc, const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  int r = vfscanf_l(f, loc, fmt, ap);
  va_end(ap);
  return r;
}

int scanf_l(void* loc, const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  int r = vscanf_l(loc, fmt, ap);
  va_end(ap);
  return r;
}

int sscanf_l(const char* s, void* loc, const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  int r = vsscanf_l(s, loc, fmt, ap);
  va_end(ap);
  return r;
}

long strtol_l(const char* s, char** end, int base, void* loc) {
  WITH(loc, strtol(s, end, base));
}

unsigned long strtoul_l(const char* s, char** end, int base, void* loc) {
  WITH(loc, strtoul(s, end, base));
}

long long strtoll_l(const char* s, char** end, int base, void* loc) {
  WITH(loc, strtoll(s, end, base));
}

unsigned long long strtoull_l(const char* s, char** end, int base, void* loc) {
  WITH(loc, strtoull(s, end, base));
}

long long strtoq_l(const char* s, char** end, int base, void* loc) {
  return strtoll_l(s, end, base, loc);
}

unsigned long long strtouq_l(const char* s, char** end, int base, void* loc) {
  return strtoull_l(s, end, base, loc);
}

intmax_t strtoimax_l(const char* s, char** end, int base, void* loc) {
  return strtoll_l(s, end, base, loc);
}

uintmax_t strtoumax_l(const char* s, char** end, int base, void* loc) {
  return strtoull_l(s, end, base, loc);
}

double atof_l(const char* s, void* loc) {
  WITH(loc, atof(s));
}

int atoi_l(const char* s, void* loc) {
  WITH(loc, atoi(s));
}

long atol_l(const char* s, void* loc) {
  WITH(loc, atol(s));
}

long long atoll_l(const char* s, void* loc) {
  WITH(loc, atoll(s));
}

char* strptime_l(const char* s, const char* fmt, struct tm* tm, void* loc) {
  WITH(loc, strptime(s, fmt, tm));
}

long wcstol_l(const wchar_t* s, wchar_t** end, int base, void* loc) {
  WITH(loc, wcstol(s, end, base));
}

unsigned long wcstoul_l(const wchar_t* s, wchar_t** end, int base, void* loc) {
  WITH(loc, wcstoul(s, end, base));
}

long long wcstoll_l(const wchar_t* s, wchar_t** end, int base, void* loc) {
  WITH(loc, wcstoll(s, end, base));
}

unsigned long long wcstoull_l(const wchar_t* s, wchar_t** end, int base, void* loc) {
  WITH(loc, wcstoull(s, end, base));
}

double wcstod_l(const wchar_t* s, wchar_t** end, void* loc) {
  WITH(loc, wcstod(s, end));
}

float wcstof_l(const wchar_t* s, wchar_t** end, void* loc) {
  WITH(loc, wcstof(s, end));
}

long double wcstold_l(const wchar_t* s, wchar_t** end, void* loc) {
  WITH(loc, wcstold(s, end));
}

int tolower_l(int c, void* loc) {
  return __tolower_l(c, loc);
}

int toupper_l(int c, void* loc) {
  return __toupper_l(c, loc);
}
