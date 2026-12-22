
/* The C library functions that the C++ libraries (libstdc++, libc++) of arm64 programs refer to and that
   no other file has. Files do not exist. */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef int wchar;
typedef int wint;
typedef void* locale_t_;
extern int vsnprintf(char*, size_t, const char*, va_list);
extern double strtod(const char*, char**);
extern float strtof(const char*, char**);
extern long double strtold(const char*, char**);
extern int atexit(void (*)(void));
extern unsigned long long strtoull(const char*, char**, int);
extern long long strtoll(const char*, char**, int);

#if !defined(__arm__) /* the 32-bit ARM variants get these from cxx.c and unsupported.c */
void* __dso_handle;

#include "cxa-atexit.h"

#endif
extern void _tlv_atexit(void (*)(void*), void*);

/* As libSystem does it: the destructor runs when the thread ends. */
int __cxa_thread_atexit(void (*f)(void*), void* arg, void* dso) {
  (void)dso;
  _tlv_atexit(f, arg);
  return 0;
}

#if !defined(__arm__) /* the 32-bit ARM variants get these from cxx.c and unsupported.c */
extern void* emu_aligned(size_t, size_t);
extern void* malloc_default_zone(void);
extern void* malloc_zone_memalign(void*, size_t, size_t);

extern int* __error(void);

/* As libmalloc: from the default zone, which is AddressSanitizer's zone when its dylib interposes
   malloc_default_zone (dyld/interposable.c). ASan does not interpose aligned_alloc itself. */
void* aligned_alloc(size_t align, size_t size) {
  if (!align || (align & (align - 1)) || size % align) { /* macOS: a power of two, and the size a multiple of it */
    *__error() = 22; /* EINVAL */
    return 0;
  }
  return malloc_zone_memalign(malloc_default_zone(), align < sizeof(void*) ? sizeof(void*) : align, size);
}

int posix_memalign(void** p, size_t align, size_t size) {
  if (align < sizeof(void*) || (align & (align - 1)))
    return 22;
  void* q = emu_aligned(align, size);

  if (!q)
    return 12;
  *p = q;
  return 0;
}

#endif
wchar* wmemchr(const wchar* s, wchar c, size_t n) {
  for (; n; n--, s++)
    if (*s == c)
      return (wchar*)s;

  return 0;
}

int wmemcmp(const wchar* a, const wchar* b, size_t n) {
  for (; n; n--, a++, b++)
    if (*a != *b)
      return *a < *b ? -1 : 1;

  return 0;
}

wchar* wmemcpy(wchar* d, const wchar* s, size_t n) {
  return memcpy(d, s, n * 4);
}

wchar* wmemmove(wchar* d, const wchar* s, size_t n) {
  return memmove(d, s, n * 4);
}

wchar* wmemset(wchar* d, wchar c, size_t n) {
  for (size_t i = 0; i < n; i++)
    d[i] = c;

  return d;
}

extern size_t strftime(char* b, size_t n, const char* f, const void* t); /* libc/strftime.c */

size_t strftime_l(char* b, size_t n, const char* f, const void* t, void* l) {
  (void)l;
  return strftime(b, n, f, t);
}

size_t wcsftime(wchar* b, size_t n, const wchar* f, const void* t) {
  (void)b;
  (void)n;
  (void)f;
  (void)t;
  return 0;
}

/* Wide to narrow: the digits of a number are ASCII. */
static size_t narrow(const wchar* s, char* b, size_t n) {
  size_t i = 0;

  while (s[i] && i + 1 < n) {
    b[i] = s[i] > 127 ? '?' : s[i];
    i++;
  }

  b[i] = 0;
  return i;
}

#define WCS(name, type, call)                                                                      \
  type name(const wchar* s, wchar** e, int base) {                                                 \
    char b[128];                                                                                   \
    size_t n = narrow(s, b, sizeof b);                                                             \
    char* end;                                                                                     \
    type v = call;                                                                                 \
    if (e)                                                                                         \
      *e = (wchar*)s + (end - b);                                                                  \
    (void)n;                                                                                       \
    return v;                                                                                      \
  }
WCS(wcstol, long, (long)strtoll(b, &end, base))
WCS(wcstoul, unsigned long, (unsigned long)strtoull(b, &end, base))
WCS(wcstoll, long long, strtoll(b, &end, base))
WCS(wcstoull, unsigned long long, strtoull(b, &end, base))
#define WCSF(name, type, conv)                                                                           \
  type name(const wchar* s, wchar** e) {                                                           \
    char b[128];                                                                                   \
    char* end;                                                                                     \
    narrow(s, b, sizeof b);                                                                        \
    type v = conv(b, &end);                                                                      \
    if (e)                                                                                         \
      *e = (wchar*)s + (end - b);                                                                  \
    return v;                                                                                      \
  }
WCSF(wcstod, double, strtod)
WCSF(wcstof, float, strtof)
WCSF(wcstold, long double, strtold)

int snprintf_l(char* b, size_t n, void* l, const char* f, ...) {
  va_list ap;
  int r;
  (void)l;
  va_start(ap, f);
  r = vsnprintf(b, n, f, ap);
  va_end(ap);
  return r;
}

int asprintf_l(char** out, void* l, const char* f, ...) {
  va_list ap, ap2;
  int r;
  (void)l;
  va_start(ap, f);
  va_copy(ap2, ap);
  r = vsnprintf(0, 0, f, ap);
  *out = malloc(r + 1);
  if (*out)
    vsnprintf(*out, r + 1, f, ap2);
  va_end(ap);
  va_end(ap2);
  return r;
}

int swprintf(wchar* b, size_t n, const wchar* f, ...) {
  (void)b;
  (void)n;
  (void)f;
  return -1;
}

int catopen(const char* n, int f) {
  (void)n;
  (void)f;
  return -1;
}

char* catgets(int c, int s, int m, const char* d) {
  (void)c;
  (void)s;
  (void)m;
  return (char*)d;
}

int catclose(int c) {
  (void)c;
  return 0;
}

wint getwc(void* f) {
  (void)f;
  return -1;
}

wint fputwc(wchar c, void* f) {
  (void)c;
  (void)f;
  return -1;
}

wint ungetwc(wint c, void* f) {
  (void)c;
  (void)f;
  return -1;
}

/* The number of the thread: libc++abi tells a recursive initialization of a static from one in another thread by it. */
int pthread_mach_thread_np(void* t) {
  extern int pthread_threadid_np(unsigned long, uint64_t*);
  uint64_t id = 0;

  pthread_threadid_np((unsigned long)t, &id);
  return (int)id;
}

extern void *__stdinp, *__stdoutp, *__stderrp;

extern int emu_clock_ns(int id, uint64_t* ns);

/* With --fixed-clock: a clock that advances by a microsecond for every reading. */
int clock_gettime(int clk, long* ts) {
  static long long fixed = 1000000LL * 1000000000LL;
  uint64_t ns;
  int r = emu_clock_ns(clk, &ns);

  if (r < 0)
    return -1;
  if (r > 0) {
    fixed += 1000;
    ns = (uint64_t)fixed;
  }

  ts[0] = (long)(ns / 1000000000u);
  ts[1] = (long)(ns % 1000000000u);
  return 0;
}

/* libgomp calls clock_getres. */
int clock_getres(int clk, long* ts) {
  (void)clk;
  if (ts) {
    ts[0] = 0;
    ts[1] = 1;
  }
  return 0;
}

wint putwc(wchar c, void* f) {
  (void)c;
  (void)f;
  return -1;
}
