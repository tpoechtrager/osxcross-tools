/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The scanf family: sscanf, vsscanf, fscanf, vfscanf, scanf and vscanf over one engine. The input is read one
   character at a time with a single character of lookahead, so the engine works on strings and on unbuffered
   streams alike. The wide functions (libc/stdio/stdio-wide.c) use it with wide characters as input. */
#include <errno.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mrun-wformat.h"

#include "mrun-locale.h"

extern double strtod(const char*, char**);
extern float strtof(const char*, char**);
extern long double strtold(const char*, char**);
extern size_t wcrtomb(char*, int, void*);

struct src {
  int (*get)(struct src*);
  void (*unget)(struct src*, int);
  const char* s;  /* string input */
  const int* ws;  /* wide string input */
  FILE* fp;       /* stream input */
  const int* wf;  /* the wide format of the wide functions, which read wide characters; else NULL */
  const char* f0; /* the start of the format that is parsed */
  char radix;     /* the decimal point of a wide function */
  int (*wget)(FILE*); /* wide stream input: fgetwc and ungetwc */
  int (*wunget)(int, FILE*);
  long nread;
};

static int src_get(struct src* in) {
  int c = in->get(in);

  if (c != EOF)
    in->nread++;
  return c;
}

static void src_unget(struct src* in, int c) {
  if (c != EOF) {
    in->unget(in, c);
    in->nread--;
  }
}

static int str_get(struct src* in) {
  return *in->s ? (unsigned char)*in->s++ : EOF;
}

static void str_unget(struct src* in, int c) {
  (void)c;
  in->s--;
}

static int file_get(struct src* in) {
  return fgetc(in->fp);
}

static void file_unget(struct src* in, int c) {
  ungetc(c, in->fp);
}

static int is_space(int c) {
  return c == ' ' || (c >= 9 && c <= 13);
}

static int is_input_space(const struct src* in, int c) {
  return in->wf ? iswspace(c) : is_space(c);
}

/* The character of the format at f. */
static int fmt_char(const struct src* in, const char* f) {
  return in->wf ? in->wf[f - in->f0] : (unsigned char)*f;
}

/* The members of a %[ set of a wide format, n characters. As in the BSD libc, a wide format has no ranges: '-' is a
   member like any other. */
static int in_wide_set(const int* set, long n, int c) {
  while (n--) {
    if (*set++ == c)
      return 1;
  }

  return 0;
}
static int digit_value(int c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'z')
    return c - 'a' + 10;
  if (c >= 'A' && c <= 'Z')
    return c - 'A' + 10;
  return 99;
}

static int lc(int c) {
  return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

/* Stores v in the object p points to, of the size that the length modifier selects. */
static void store_int(void* p, int len, unsigned long long v) {
  switch (len) {
    case -2:
      *(unsigned char*)p = (unsigned char)v;
      break;
    case -1:
      *(unsigned short*)p = (unsigned short)v;
      break;
    case 1:
      *(unsigned long*)p = (unsigned long)v;
      break;
    case 2:
      *(unsigned long long*)p = v;
      break;
    default:
      *(unsigned*)p = (unsigned)v;
  }
}

/* One character of a UTF-8 sequence for the wide conversions. Returns the code point, -1 on an invalid sequence,
   EOF at the end of the input. */
static int get_wide(struct src* in, int first, int* more) {
  int n, c;
  unsigned cp;

  (void)more;
  if (first < 0x80)
    return first;
  if (first >= 0xc2 && first < 0xe0)
    n = 1, cp = (unsigned)first & 0x1f;
  else if (first >= 0xe0 && first < 0xf0)
    n = 2, cp = (unsigned)first & 0x0f;
  else if (first >= 0xf0 && first < 0xf5)
    n = 3, cp = (unsigned)first & 0x07;
  else
    return -1;

  while (n--) {
    c = src_get(in);
    if (c == EOF || (c & 0xc0) != 0x80)
      return -1;
    cp = cp << 6 | ((unsigned)c & 0x3f);
  }

  return (int)cp;
}

/* Stores the input character c in the array of %s, %c or %[: wide (w) or bytes (d). k counts the elements written.
   0, or -1 for a character that cannot be converted. */
static int store_char(struct src* in, char* d, int* w, long* k, int c) {
  if (in->wf && d && !w) {
    size_t n = wcrtomb(d + *k, c, 0);

    if (n == (size_t)-1)
      return -1;
    *k += (long)n;
    return 0;
  }

  if (w && !in->wf && (c = get_wide(in, c, 0)) < 0)
    return -1;

  if (w)
    w[*k] = c;
  else if (d)
    d[*k] = (char)c;
  ++*k;
  return 0;
}

#define ASSIGN_MAX 2048
#define MAXPOS 32

/* Pushes back what was read after position mark of the collected characters, and the lookahead character c. */
static void rewind_to(struct src* in, const char* buf, int n, int mark, int c) {
  src_unget(in, c);
  while (n > mark)
    src_unget(in, (unsigned char)buf[--n]);
}

int __mrun_vscanf(struct src* in, const char* f, va_list ap) {
  int assigned = 0, npos = 0, i;
  void* posarg[MAXPOS];

  /* "%n$" selects the n-th pointer argument, as on Darwin: collect the arguments first. */
  for (i = 0; f[i]; i++) {
    if (f[i] == '%' && f[i + 1] != '%') {
      int k = i + 1, num = 0;

      while (f[k] >= '0' && f[k] <= '9' && num < 1000)
        num = num * 10 + (f[k++] - '0');
      if (f[k] == '$' && num > npos)
        npos = num > MAXPOS ? MAXPOS : num;
    } else if (f[i] == '%') {
      i++;
    }
  }

  for (i = 0; i < npos; i++)
    posarg[i] = va_arg(ap, void*);

#define NEXT(type) (pos > 0 && pos <= npos ? (type)posarg[pos - 1] : npos ? (type)0 : va_arg(ap, type))

  for (; *f; f++) {
    int suppress = 0, len = 0, width = 0, c, pos = 0;
    char conv;

    if (is_space((unsigned char)*f)) {
      while ((c = src_get(in)) != EOF && is_input_space(in, c))
        ;
      src_unget(in, c);
      continue;
    }

    if (*f != '%') {
      c = src_get(in);

      if (c == EOF)
        goto input_failure;
      if (c != fmt_char(in, f)) {
        src_unget(in, c);
        goto match_failure;
      }

      continue;
    }

    f++;
    {
      const char* g = f;
      int num = 0;

      while (*g >= '0' && *g <= '9' && num < 1000)
        num = num * 10 + (*g++ - '0');
      if (*g == '$' && num > 0)
        pos = num, f = g + 1;
    }

    if (*f == '*')
      suppress = 1, f++;
    while (*f >= '0' && *f <= '9') {
      if (width < 100000000)
        width = width * 10 + (*f - '0');
      f++;
    }

    for (;; f++) {
      if (*f == 'h')
        len = len == -1 ? -2 : -1;
      else if (*f == 'l')
        len = len == 1 ? 2 : 1;
      else if (*f == 'j' || *f == 'q')
        len = 2;
      else if (*f == 'z' || *f == 't')
        len = 1;
      else if (*f == 'L')
        len = 3;
      else
        break;
    }

    conv = *f;
    if (!conv)
      break;

    if (conv == 'C' || conv == 'S') {
      conv = (char)(conv | 32);
      len = 1;
    }

    if (conv == 'D' || conv == 'O' || conv == 'U') {
      conv = (char)(conv | 32);
      len = 1;
    }

    if (conv == '%') {
      while ((c = src_get(in)) != EOF && is_input_space(in, c))
        ;
      if (c == EOF)
        goto input_failure;
      if (c != '%') {
        src_unget(in, c);
        goto match_failure;
      }

      continue;
    }

    if (conv == 'n') {
      if (!suppress)
        store_int(NEXT(void*), len, (unsigned long long)in->nread);
      continue;
    }

    if (conv != 'c' && conv != '[') {
      while ((c = src_get(in)) != EOF && is_input_space(in, c))
        ;
      src_unget(in, c);
    }

    switch (conv) {
      case 'd':
      case 'i':
      case 'o':
      case 'u':
      case 'x':
      case 'X':
      case 'p': {
        char buf[ASSIGN_MAX + 4];
        int n = 0, base = conv == 'o' ? 8 : (conv == 'x' || conv == 'X' || conv == 'p') ? 16 : conv == 'i' ? 0 : 10;
        int digits = 0, limit = width ? width : 1 << 30;
        unsigned long long v;

        c = src_get(in);

        if ((c == '+' || c == '-') && n < limit) {
          buf[n++] = (char)c;
          c = src_get(in);
        }

        if ((base == 0 || base == 16) && c == '0' && n + 1 <= limit) {
          buf[n++] = '0';
          digits = 1;
          c = src_get(in);

          if ((c == 'x' || c == 'X') && n + 1 <= limit) {
            buf[n++] = (char)c;
            base = 16;
            digits = 0;
            c = src_get(in);
          } else if (base == 0) {
            base = 8;
          }
        } else if (base == 0) {
          base = 10;
        }

        while (c != EOF && n < limit && digit_value(c) < base) {
          if (n < ASSIGN_MAX)
            buf[n++] = (char)c;
          digits++;
          c = src_get(in);
        }

        if (!digits && n > 0 && (buf[n - 1] == 'x' || buf[n - 1] == 'X')) {
          /* "0x" without a hex digit is the number 0 and the x stays in the input, as on Darwin */
          rewind_to(in, buf, n, n - 1, c);
          n--;
          digits = 1;
          c = EOF;
        }

        src_unget(in, c);

        if (!digits) {
          if (c == EOF && n == 0)
            goto input_failure;
          goto match_failure;
        }

        buf[n] = 0;

        if (conv == 'd' || conv == 'i')
          v = (unsigned long long)strtoll(buf, 0, base);
        else
          v = strtoull(buf, 0, base);

        if (!suppress) {
          void* p = NEXT(void*);

          if (conv == 'p')
            *(void**)p = (void*)(uintptr_t)v;
          else
            store_int(p, len, v);
          assigned++;
        }
      } break;

      case 'e':
      case 'E':
      case 'f':
      case 'F':
      case 'g':
      case 'G':
      case 'a':
      case 'A': {
        char buf[ASSIGN_MAX + 8];
        int n = 0, limit = width ? width : 1 << 30, digits = 0, hex = 0;
        long double ld;

        c = src_get(in);

#define KEEP()                         \
  do {                                 \
    if (n < ASSIGN_MAX)                \
      buf[n++] = (char)c;              \
    c = src_get(in);                   \
    taken++;                           \
  } while (0)
        {
          int taken = 0;

          if ((c == '+' || c == '-') && taken < limit)
            KEEP();

          if (lc(c) == 'i' || lc(c) == 'n') {
            const char* word = lc(c) == 'i' ? "inf" : "nan";
            int k;

            for (k = 0; k < 3 && taken < limit && lc(c) == word[k]; k++)
              KEEP();
            if (k < 3) {
              src_unget(in, c);
              goto match_failure;
            }

            /* A partial "infinity" or "nan(" leaves the rest in the input and the value is inf or nan. */
            if (word[0] == 'i') {
              static const char rest[] = "inity";
              int mark = n;

              for (k = 0; k < 5 && taken < limit && lc(c) == rest[k]; k++)
                KEEP();
              if (k > 0 && k < 5) {
                rewind_to(in, buf, n, mark, c);
                n = mark;
                c = EOF;
              }
            } else if (c == '(' && taken < limit) {
              int mark = n;

              KEEP();
              while (taken < limit && c != EOF && c != ')' && (digit_value(c) < 36 || c == '_'))
                KEEP();
              if (c != ')' || taken >= limit) {
                rewind_to(in, buf, n, mark, c);
                n = mark;
                c = EOF;
              } else {
                KEEP();
              }
            }

            digits = 1;
          } else {
            if (c == '0' && taken < limit) {
              KEEP();
              digits = 1;

              if ((lc(c) == 'x') && taken < limit) {
                KEEP();
                hex = 1;
                digits = 0;
              }
            }

            while (c != EOF && taken < limit && digit_value(c) < (hex ? 16 : 10)) {
              KEEP();
              digits = 1;
            }

            if (c != EOF && (char)c == (in->wf ? in->radix : mrun_radix(MRUN_CURRENT_LOCALE)[0]) && taken < limit) {
              KEEP();

              while (c != EOF && taken < limit && digit_value(c) < (hex ? 16 : 10)) {
                KEEP();
                digits = 1;
              }
            }

            if (hex && !digits && n > 0 && (buf[n - 1] == 'x' || buf[n - 1] == 'X')) {
              /* "0x" without a hex digit is the number 0 and the x stays in the input, as on Darwin */
              rewind_to(in, buf, n, n - 1, c);
              n--;
              digits = 1;
              hex = 0;
              c = EOF;
            }

            if (digits && c != EOF && taken < limit && lc(c) == (hex ? 'p' : 'e')) {
              int mark = n;

              KEEP();
              if ((c == '+' || c == '-') && taken < limit)
                KEEP();

              if (!(c >= '0' && c <= '9')) {
                /* An exponent without digits stays in the input ("1e" reads the number 1) */
                rewind_to(in, buf, n, mark, c);
                n = mark;
                c = EOF;
              } else {
                while (c >= '0' && c <= '9' && taken < limit)
                  KEEP();
              }
            }
          }
        }

        src_unget(in, c);

        if (!digits) {
          if (c == EOF && n == 0)
            goto input_failure;
          goto match_failure;
        }

        buf[n] = 0;

        if (!suppress) {
          void* p = NEXT(void*);

          if (len == 3) {
            ld = strtold(buf, 0);
            *(long double*)p = ld;
          } else if (len == 1) {
            *(double*)p = strtod(buf, 0);
          } else {
            *(float*)p = strtof(buf, 0);
          }

          assigned++;
        }
      } break;

      case 's': {
        char* d = suppress ? 0 : NEXT(char*);
        int* w = len == 1 ? (int*)d : 0;
        int limit = width ? width : 1 << 30, i = 0;
        long k = 0;

        c = src_get(in);
        if (c == EOF)
          goto input_failure;

        while (c != EOF && !is_input_space(in, c) && i < limit) {
          if (store_char(in, d, w, &k, c)) {
            if (in->wf)
              goto input_failure;
            goto match_failure;
          }
          i++;
          c = src_get(in);
        }

        src_unget(in, c);

        if (d) {
          w ? (void)(w[k] = 0) : (void)(d[k] = 0);
          assigned++;
        }
      } break;

      case 'c': {
        char* d = suppress ? 0 : NEXT(char*);
        int* w = len == 1 ? (int*)d : 0;
        int cnt = width ? width : 1, i;
        long k = 0;

        for (i = 0; i < cnt; i++) {
          c = src_get(in);

          if (c == EOF) {
            /* A short read is accepted, as in the BSD libc: only an empty read fails. */
            if (i == 0)
              goto input_failure;
            break;
          }

          if (store_char(in, d, w, &k, c)) {
            if (in->wf)
              goto input_failure;
            goto match_failure;
          }
        }

        if (d)
          assigned++;
      } break;

      case '[': {
        unsigned char set[256];
        int neg = 0, i, limit = width ? width : 1 << 30, taken = 0;
        long k = 0, nset;
        const char* first;
        char* d = suppress ? 0 : NEXT(char*);
        int* w = len == 1 ? (int*)d : 0;

        memset(set, 0, sizeof set);
        f++;
        if (*f == '^')
          neg = 1, f++;
        first = f;

        /* A ']' first in the set belongs to it. */
        i = 0;
        for (;; f++, i++) {
          unsigned char a = (unsigned char)*f;

          if (!a)
            break;
          if (a == ']' && i > 0)
            break;
          set[a] = 1;

          /* As in the BSD libc, the end of a range can start the next one (a-c-e), and a '-' before a smaller
             character is a member. */
          while (f[1] == '-' && f[2] && f[2] != ']' && (unsigned char)f[2] >= a) {
            unsigned char b = (unsigned char)f[2];

            while (a < b)
              set[++a] = 1;
            f += 2;
            i += 2;
          }
        }

        nset = f - first;
        c = src_get(in);

        while (c != EOF && taken < limit &&
               (in->wf ? in_wide_set(in->wf + (first - in->f0), nset, c) : set[(unsigned char)c]) != neg) {
          if (store_char(in, d, w, &k, c)) {
            if (in->wf)
              goto input_failure;
            goto match_failure;
          }
          taken++;
          c = src_get(in);
        }

        src_unget(in, c);

        if (taken == 0) {
          if (c == EOF)
            goto input_failure;
          goto match_failure;
        }

        /* A quirk of Darwin's wide functions: %[ without l that ends with the input fails if nothing was assigned
           before it, and stores no NUL. */
        if (in->wf && len != 1 && c == EOF && !assigned)
          goto input_failure;

        if (d) {
          w ? (void)(w[k] = 0) : (void)(d[k] = 0);
          assigned++;
        }
      } break;

      default:
        goto match_failure;
    }

    continue;
  }

  return assigned;

input_failure:
  return assigned ? assigned : EOF;

match_failure:
  return assigned;
}

static int wstr_get(struct src* in) {
  return *in->ws ? *in->ws++ : EOF;
}

static void wstr_unget(struct src* in, int c) {
  (void)c;
  in->ws--;
}

static int scan_wide(struct src* in, const int* wf, va_list ap, char radix) {
  char local[256];
  char* f = mrun_narrow_format(wf, local, sizeof local, 1);
  int r;

  if (!f) {
    errno = ENOMEM;
    return EOF;
  }

  in->wf = wf;
  in->f0 = f;
  in->radix = radix;
  in->nread = 0;
  r = __mrun_vscanf(in, f, ap);
  if (f != local)
    free(f);
  return r;
}

int __mrun_vswscanf(const int* s, const int* wf, va_list ap, char radix) {
  struct src in;

  in.get = wstr_get;
  in.unget = wstr_unget;
  in.ws = s;
  return scan_wide(&in, wf, ap, radix);
}

static int wfile_get(struct src* in) {
  return in->wget(in->fp);
}

static void wfile_unget(struct src* in, int c) {
  in->wunget(c, in->fp);
}

/* get and unget are fgetwc and ungetwc, which libc/stdio/stdio-wide.c passes in: the narrow functions do not link them. */
int __mrun_vfwscanf(FILE* fp, const int* wf, va_list ap, int (*get)(FILE*), int (*unget)(int, FILE*), char radix) {
  struct src in;

  in.wget = get;
  in.wunget = unget;
  in.get = wfile_get;
  in.unget = wfile_unget;
  in.fp = fp;
  return scan_wide(&in, wf, ap, radix);
}

int vsscanf(const char* s, const char* f, va_list ap) {
  struct src in;

  in.get = str_get;
  in.unget = str_unget;
  in.s = s;
  in.wf = NULL;
  in.nread = 0;
  return __mrun_vscanf(&in, f, ap);
}

int vfscanf(FILE* fp, const char* f, va_list ap) {
  struct src in;
  int r;

  in.get = file_get;
  in.unget = file_unget;
  in.fp = fp;
  in.wf = NULL;
  in.nread = 0;
  flockfile(fp); /* the input of one call stays together */
  r = __mrun_vscanf(&in, f, ap);
  funlockfile(fp);
  return r;
}

int vscanf(const char* f, va_list ap) {
  return vfscanf(stdin, f, ap);
}

int sscanf(const char* s, const char* f, ...) {
  va_list ap;
  int r;

  va_start(ap, f);
  r = vsscanf(s, f, ap);
  va_end(ap);
  return r;
}

int fscanf(FILE* fp, const char* f, ...) {
  va_list ap;
  int r;

  va_start(ap, f);
  r = vfscanf(fp, f, ap);
  va_end(ap);
  return r;
}

int scanf(const char* f, ...) {
  va_list ap;
  int r;

  va_start(ap, f);
  r = vfscanf(stdin, f, ap);
  va_end(ap);
  return r;
}
