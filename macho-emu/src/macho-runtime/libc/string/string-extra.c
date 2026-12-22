/* The functions of string.h and strings.h that the other files of string/ do not have. Return values are those of macOS 26. */
#undef _FORTIFY_SOURCE
#define _FORTIFY_SOURCE 0 /* the checked macros would rename stpcpy and stpncpy */
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

extern int tolower(int);
extern size_t strnlen(const char*, size_t); /* the iPhoneOS 4.2 SDK does not declare it */
extern int strcasecmp(const char*, const char*);
extern int strncasecmp(const char*, const char*, size_t);

char* stpcpy(char* d, const char* s) {
  while ((*d = *s++))
    d++;
  return d;
}

char* stpncpy(char* d, const char* s, size_t n) {
  size_t len = strnlen(s, n);

  memcpy(d, s, len);
  memset(d + len, 0, n - len);
  return d + len;
}

char* __stpcpy_chk(char* d, const char* s, size_t os) {
  (void)os;
  return stpcpy(d, s);
}

char* __stpncpy_chk(char* d, const char* s, size_t n, size_t os) {
  (void)os;
  return stpncpy(d, s, n);
}

char* strndup(const char* s, size_t n) {
  size_t len = strnlen(s, n);
  char* p = malloc(len + 1);

  if (!p)
    return NULL;
  memcpy(p, s, len);
  p[len] = 0;
  return p;
}

void* memccpy(void* d, const void* s, int c, size_t n) {
  unsigned char* a = d;
  const unsigned char* b = s;

  while (n--) {
    if ((*a++ = *b++) == (unsigned char)c)
      return a;
  }

  return NULL;
}

void* memmem(const void* h, size_t hl, const void* n, size_t nl) {
  const unsigned char *a = h, *b = n;
  size_t i;

  if (!nl) /* Darwin: NULL, not the haystack */
    return NULL;
  if (hl < nl)
    return NULL;
  for (i = 0; i <= hl - nl; i++)
    if (a[i] == b[0] && !memcmp(a + i, b, nl))
      return (void*)(a + i);
  return NULL;
}

char* strnstr(const char* s, const char* find, size_t slen) {
  size_t len = strlen(find);

  if (!len)
    return (char*)s;
  for (; slen >= len && *s; s++, slen--)
    if (*s == *find && !strncmp(s, find, len))
      return (char*)s;
  return NULL;
}

char* strcasestr(const char* s, const char* find) {
  size_t len = strlen(find);

  if (!len)
    return (char*)s;
  for (; *s; s++)
    if (!strncasecmp(s, find, len))
      return (char*)s;
  return NULL;
}

char* strchrnul(const char* s, int c) {
  while (*s && *s != (char)c)
    s++;
  return (char*)s;
}

char* strsep(char** sp, const char* delim) {
  char *s = *sp, *p;

  if (!s)
    return NULL;
  for (p = s; *p; p++) {
    const char* d;

    for (d = delim; *d; d++) {
      if (*d == *p) {
        *p = 0;
        *sp = p + 1;
        return s;
      }
    }
  }

  *sp = NULL;
  return s;
}

/* The same result as memcmp, as on Darwin: the difference of the first differing bytes. */
int bcmp(const void* x, const void* y, size_t n) {
  return memcmp(x, y, n);
}

char* index(const char* s, int c) {
  return strchr(s, c);
}

char* rindex(const char* s, int c) {
  return strrchr(s, c);
}

/* A trailing odd byte is not copied; a negative length does nothing. */
void swab(const void* from, void* to, ssize_t n) {
  const char* a = from;
  char* b = to;

  for (; n > 1; n -= 2, a += 2, b += 2) {
    char t = a[0];

    b[0] = a[1];
    b[1] = t;
  }
}

int ffs(int i) {
  return i ? __builtin_ctz((unsigned)i) + 1 : 0;
}

int ffsl(long i) {
  return i ? __builtin_ctzl((unsigned long)i) + 1 : 0;
}

int ffsll(long long i) {
  return i ? __builtin_ctzll((unsigned long long)i) + 1 : 0;
}

int fls(int i) {
  return i ? (int)(8 * sizeof i) - __builtin_clz((unsigned)i) : 0;
}

int flsl(long i) {
  return i ? (int)(8 * sizeof i) - __builtin_clzl((unsigned long)i) : 0;
}

int flsll(long long i) {
  return i ? (int)(8 * sizeof i) - __builtin_clzll((unsigned long long)i) : 0;
}

int strcasecmp_l(const char* a, const char* b, void* loc) {
  (void)loc;
  return strcasecmp(a, b);
}

int strncasecmp_l(const char* a, const char* b, size_t n, void* loc) {
  (void)loc;
  return strncasecmp(a, b, n);
}

/* C11 Annex K, as in Darwin: fills smax bytes and returns EOVERFLOW when n is larger. */
int memset_s(void* s, size_t smax, int c, size_t n) {
  volatile unsigned char* p = s;
  size_t i;
  int r = 0;

  if (!s)
    return EINVAL;
  if (n > smax) {
    r = EOVERFLOW;
    n = smax;
  }

  for (i = 0; i < n; i++)
    p[i] = (unsigned char)c;
  return r;
}

int timingsafe_bcmp(const void* x, const void* y, size_t n) {
  const unsigned char *a = x, *b = y;
  unsigned char diff = 0;

  while (n--)
    diff |= *a++ ^ *b++;
  return diff != 0;
}
