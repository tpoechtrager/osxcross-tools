/* The string functions of <wchar.h> and the collation functions. wchar_t is int on Darwin. The C locale
   collates by byte value. The other locales do too: the collation tables of macOS (LC_COLLATE) are not
   implemented, so a locale such as en_US.UTF-8 sorts by code point, where macOS sorts a, A, ä, b, B. */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

typedef int wchar;

size_t wcslen(const wchar* s) {
  size_t n = 0;

  while (s[n])
    n++;
  return n;
}

size_t wcsnlen(const wchar* s, size_t max) {
  size_t n = 0;

  while (n < max && s[n])
    n++;
  return n;
}

wchar* wcscpy(wchar* d, const wchar* s) {
  wchar* r = d;

  while ((*d++ = *s++))
    ;
  return r;
}

wchar* wcsncpy(wchar* d, const wchar* s, size_t n) {
  wchar* r = d;

  for (; n && (*d = *s); n--, d++, s++)
    ;
  for (; n; n--)
    *d++ = 0;
  return r;
}

wchar* wcscat(wchar* d, const wchar* s) {
  wcscpy(d + wcslen(d), s);
  return d;
}

wchar* wcsncat(wchar* d, const wchar* s, size_t n) {
  wchar* e = d + wcslen(d);

  for (; n && *s; n--)
    *e++ = *s++;
  *e = 0;
  return d;
}

size_t wcslcpy(wchar* d, const wchar* s, size_t n) {
  size_t len = wcslen(s);

  if (n) {
    size_t k = len < n - 1 ? len : n - 1;

    for (size_t i = 0; i < k; i++)
      d[i] = s[i];
    d[k] = 0;
  }
  return len;
}

size_t wcslcat(wchar* d, const wchar* s, size_t n) {
  size_t dl = wcsnlen(d, n);

  if (dl == n)
    return n + wcslen(s);
  return dl + wcslcpy(d + dl, s, n - dl);
}

/* -1, 0 or 1; wchar_t is signed, so L"\x80000000" is less than L"a" (as measured on macOS 26). */
int wcscmp(const wchar* a, const wchar* b) {
  for (; *a == *b; a++, b++)
    if (!*a)
      return 0;
  return (int)((unsigned)*a - (unsigned)*b); /* the difference, as the BSD libc of Darwin */
}

int wcsncmp(const wchar* a, const wchar* b, size_t n) {
  for (; n; n--, a++, b++) {
    if (*a != *b)
      return (int)((unsigned)*a - (unsigned)*b);
    if (!*a)
      break;
  }
  return 0;
}

wchar* wcschr(const wchar* s, wchar c) {
  for (;; s++) {
    if (*s == c)
      return (wchar*)s;
    if (!*s)
      return 0;
  }
}

wchar* wcsrchr(const wchar* s, wchar c) {
  const wchar* r = 0;

  for (;; s++) {
    if (*s == c)
      r = s;
    if (!*s)
      return (wchar*)r;
  }
}

wchar* wcsstr(const wchar* s, const wchar* find) {
  size_t n = wcslen(find);

  if (!n)
    return (wchar*)s;
  for (; *s; s++)
    if (*s == *find && !wcsncmp(s, find, n))
      return (wchar*)s;
  return 0;
}

size_t wcsspn(const wchar* s, const wchar* set) {
  size_t n = 0;

  for (; s[n] && wcschr(set, s[n]); n++)
    ;
  return n;
}

size_t wcscspn(const wchar* s, const wchar* set) {
  size_t n = 0;

  for (; s[n] && !wcschr(set, s[n]); n++)
    ;
  return n;
}

wchar* wcspbrk(const wchar* s, const wchar* set) {
  s += wcscspn(s, set);
  return *s ? (wchar*)s : 0;
}

wchar* wcstok(wchar* s, const wchar* delim, wchar** last) {
  wchar* tok;

  if (!s && !(s = *last))
    return 0;
  s += wcsspn(s, delim);
  if (!*s) {
    *last = 0;
    return 0;
  }
  tok = s;
  s += wcscspn(s, delim);
  if (*s)
    *s++ = 0;
  *last = *s ? s : 0;
  return tok;
}

wchar* wcsdup(const wchar* s) {
  size_t n = (wcslen(s) + 1) * sizeof(wchar);
  wchar* r = malloc(n);

  return r ? memcpy(r, s, n) : 0;
}

int wcscoll(const wchar* a, const wchar* b) {
  return wcscmp(a, b);
}

int wcscoll_l(const wchar* a, const wchar* b, void* l) {
  (void)l;
  return wcscmp(a, b);
}

size_t wcsxfrm(wchar* d, const wchar* s, size_t n) {
  size_t len = wcslen(s);

  if (n) {
    size_t k = len < n - 1 ? len : n - 1;

    memcpy(d, s, k * sizeof(wchar));
    d[k] = 0;
  }
  return len;
}

size_t wcsxfrm_l(wchar* d, const wchar* s, size_t n, void* l) {
  (void)l;
  return wcsxfrm(d, s, n);
}

/* The difference of the first bytes that differ, as unsigned characters (macOS 26: strcoll("a", "B") is 31). */
int strcoll(const char* a, const char* b) {
  for (; *a && *a == *b; a++, b++)
    ;
  return (unsigned char)*a - (unsigned char)*b;
}

int strcoll_l(const char* a, const char* b, void* l) {
  (void)l;
  return strcoll(a, b);
}

size_t strxfrm(char* d, const char* s, size_t n) {
  size_t len = strlen(s);

  if (n) {
    size_t k = len < n - 1 ? len : n - 1;

    memcpy(d, s, k);
    d[k] = 0;
  }
  return len;
}

size_t strxfrm_l(char* d, const char* s, size_t n, void* l) {
  (void)l;
  return strxfrm(d, s, n);
}
