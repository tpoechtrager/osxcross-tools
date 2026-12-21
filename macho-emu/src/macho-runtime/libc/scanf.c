/* The scanf family: sscanf, vsscanf, fscanf, vfscanf, scanf and vscanf over one engine. The input is read one
   character at a time with a single character of lookahead, so the engine works on strings and on unbuffered
   streams alike. */
#include <errno.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern double strtod(const char*, char**);
extern float strtof(const char*, char**);
extern long double strtold(const char*, char**);

struct src {
  int (*get)(struct src*);
  void (*unget)(struct src*, int);
  const char* s; /* string input */
  FILE* fp;      /* stream input */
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

#define ASSIGN_MAX 2048

int __emu_vscanf(struct src* in, const char* f, va_list ap) {
  int assigned = 0;

  for (; *f; f++) {
    int suppress = 0, len = 0, width = 0, c;
    char conv;

    if (is_space((unsigned char)*f)) {
      while ((c = src_get(in)) != EOF && is_space(c))
        ;
      src_unget(in, c);
      continue;
    }

    if (*f != '%') {
      c = src_get(in);

      if (c == EOF)
        goto input_failure;
      if (c != (unsigned char)*f) {
        src_unget(in, c);
        goto match_failure;
      }

      continue;
    }

    f++;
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
      while ((c = src_get(in)) != EOF && is_space(c))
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
        store_int(va_arg(ap, void*), len, (unsigned long long)in->nread);
      continue;
    }

    if (conv != 'c' && conv != '[') {
      while ((c = src_get(in)) != EOF && is_space(c))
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
          void* p = va_arg(ap, void*);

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

            if (word[0] == 'i') {
              static const char rest[] = "inity";

              for (k = 0; k < 5 && taken < limit && lc(c) == rest[k]; k++)
                KEEP();
              if (k > 0 && k < 5) {
                src_unget(in, c);
                goto match_failure;
              }
            } else if (c == '(' && taken < limit) {
              KEEP();
              while (taken < limit && c != EOF && c != ')' && (digit_value(c) < 36 || c == '_'))
                KEEP();
              if (c != ')' || taken >= limit) {
                src_unget(in, c);
                goto match_failure;
              }

              KEEP();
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

            if (c == '.' && taken < limit) {
              KEEP();

              while (c != EOF && taken < limit && digit_value(c) < (hex ? 16 : 10)) {
                KEEP();
                digits = 1;
              }
            }

            if (digits && taken < limit && lc(c) == (hex ? 'p' : 'e')) {
              int mark = n;

              KEEP();
              if ((c == '+' || c == '-') && taken < limit)
                KEEP();

              (void)mark;
              if (!(c >= '0' && c <= '9')) {
                src_unget(in, c);
                goto match_failure;
              }

              while (c >= '0' && c <= '9' && taken < limit)
                KEEP();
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
          void* p = va_arg(ap, void*);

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
        char* d = suppress ? 0 : va_arg(ap, char*);
        int* w = len == 1 ? (int*)d : 0;
        int limit = width ? width : 1 << 30, k = 0;

        c = src_get(in);
        if (c == EOF)
          goto input_failure;

        while (c != EOF && !is_space(c) && k < limit) {
          if (w) {
            int cp = get_wide(in, c, 0);

            if (cp < 0)
              goto match_failure;
            w[k] = cp;
          } else if (d) {
            d[k] = (char)c;
          }

          k++;
          c = src_get(in);
        }

        src_unget(in, c);
        if (d)
          w ? (void)(w[k] = 0) : (void)(d[k] = 0);
        if (d)
          assigned++;
      } break;

      case 'c': {
        char* d = suppress ? 0 : va_arg(ap, char*);
        int* w = len == 1 ? (int*)d : 0;
        int cnt = width ? width : 1, k;

        for (k = 0; k < cnt; k++) {
          c = src_get(in);

          if (c == EOF) {
            /* A short read is accepted, as in the BSD libc: only an empty read fails. */
            if (k == 0)
              goto input_failure;
            break;
          }

          if (w) {
            int cp = get_wide(in, c, 0);

            if (cp < 0)
              goto match_failure;
            w[k] = cp;
          } else if (d) {
            d[k] = (char)c;
          }
        }

        if (d)
          assigned++;
      } break;

      case '[': {
        unsigned char set[256];
        int neg = 0, i, k = 0, limit = width ? width : 1 << 30;
        char* d = suppress ? 0 : va_arg(ap, char*);
        int* w = len == 1 ? (int*)d : 0;

        memset(set, 0, sizeof set);
        f++;
        if (*f == '^')
          neg = 1, f++;

        /* A ']' first in the set belongs to it. */
        i = 0;
        for (;; f++, i++) {
          unsigned char a = (unsigned char)*f;

          if (!a)
            break;
          if (a == ']' && i > 0)
            break;

          if (f[1] == '-' && f[2] && f[2] != ']') {
            unsigned char b = (unsigned char)f[2], x;

            for (x = a; x <= b && x >= a; x++) {
              set[x] = 1;
              if (x == 255)
                break;
            }

            f += 2;
            i += 2;
          } else {
            set[a] = 1;
          }
        }

        c = src_get(in);

        while (c != EOF && k < limit && (set[(unsigned char)c] != neg)) {
          if (w) {
            int cp = get_wide(in, c, 0);

            if (cp < 0)
              goto match_failure;
            w[k] = cp;
          } else if (d) {
            d[k] = (char)c;
          }

          k++;
          c = src_get(in);
        }

        src_unget(in, c);

        if (k == 0) {
          if (c == EOF)
            goto input_failure;
          goto match_failure;
        }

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

int vsscanf(const char* s, const char* f, va_list ap) {
  struct src in;

  in.get = str_get;
  in.unget = str_unget;
  in.s = s;
  in.nread = 0;
  return __emu_vscanf(&in, f, ap);
}

int vfscanf(FILE* fp, const char* f, va_list ap) {
  struct src in;

  in.get = file_get;
  in.unget = file_unget;
  in.fp = fp;
  in.nread = 0;
  return __emu_vscanf(&in, f, ap);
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
