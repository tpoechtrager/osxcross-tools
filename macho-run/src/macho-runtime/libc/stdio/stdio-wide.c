/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The wide character functions of stdio (<wchar.h>), on the streams of libc/stdio/stdio.c. A stream holds multibyte
   characters in the encoding of the locale: the thread's at the time of each call. The formatted functions use the
   engines of the narrow ones (libc/stdio/vformat.c, libc/stdio/scanf.c). */
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "mrunstdio.h"
#include "mrun-locale.h"
#include "mrun-xloc.h"

typedef int wchar;
#define WEOF_ (-1)
#define INVALID ((size_t)-1)
#define INCOMPLETE ((size_t)-2)

extern size_t mbrtowc(wchar*, const char*, size_t, void*);
extern size_t wcrtomb(char*, wchar, void*);
extern int __mrun_vwformat(void (*)(void*, const wchar*, size_t), void*, const wchar*, va_list);
extern int __mrun_vswscanf(const wchar*, const wchar*, va_list, char radix);
extern int __mrun_vfwscanf(FILE*, const wchar*, va_list, int (*)(FILE*), int (*)(int, FILE*), char radix);

/* ---- orientation ---- */

int fwide(FILE* fp, int mode) {
  int r;

  flockfile(fp);
  if (mode)
    MRUN_ORIENT(fp, mode > 0 ? 1 : -1);
  r = MRUN_FX(fp)->orient;
  funlockfile(fp);
  return r;
}

/* ---- input ---- */

/* The stream is locked. An invalid sequence stays in the buffer. */
static int get_wc(FILE* fp) {
  void* st = MRUN_FX(fp)->mbs;
  wchar wc;
  size_t r;
  int cut = 0;

  MRUN_ORIENT(fp, 1);

  while (fp->_r > 0 || !__srefill(fp)) {
    r = mbrtowc(&wc, (const char*)fp->_p, (size_t)fp->_r, st);

    if (r == INVALID) {
      fp->_flags |= __SERR;
      return WEOF_;
    }

    if (r == INCOMPLETE) { /* the state holds the bytes */
      fp->_p += fp->_r;
      fp->_r = 0;
      cut = 1;
      continue;
    }

    if (!r)
      r = 1;
    fp->_p += r;
    fp->_r -= (int)r;
    return wc;
  }

  /* As on Darwin, EOF inside a character is an encoding error; the state keeps its bytes. */
  if (cut && (fp->_flags & __SEOF)) {
    fp->_flags |= __SERR;
    errno = EILSEQ;
  }

  return WEOF_;
}

int fgetwc(FILE* fp) {
  int c;

  flockfile(fp);
  c = get_wc(fp);
  funlockfile(fp);
  return c;
}

int getwc(FILE* fp) {
  return fgetwc(fp);
}

int getwchar(void) {
  return fgetwc(stdin);
}

/* The bytes of c go back to the stream, so that ftell and the byte functions see them. */
int ungetwc(int c, FILE* fp) {
  char buf[8];
  size_t n;

  if (c == WEOF_)
    return WEOF_;
  flockfile(fp);
  MRUN_ORIENT(fp, 1);
  n = wcrtomb(buf, c, 0);

  if (n == INVALID) {
    fp->_flags |= __SERR;
    c = WEOF_;
  } else {
    while (n) {
      if (ungetc((unsigned char)buf[--n], fp) == EOF) {
        c = WEOF_;
        break;
      }
    }
  }

  funlockfile(fp);
  return c;
}

/* As on Darwin, a buffer at a time: after an invalid sequence the characters of that buffer stay unread and the error
   flag stays clear, and a character cut off by EOF drops the line. The result then has no NUL. */
wchar* fgetws(wchar* s, int n, FILE* fp) {
  struct mrun_fx* x;
  wchar* d = s;
  int cut = 0;

  flockfile(fp);
  MRUN_ORIENT(fp, 1);
  x = MRUN_FX(fp);

  if (n <= 0) {
    funlockfile(fp);
    errno = EINVAL;
    return NULL;
  }

  while (n > 1 && (d == s || d[-1] != '\n') && (fp->_r > 0 || !__srefill(fp))) {
    const char* p = (const char*)fp->_p;
    const char* nl = memchr(p, '\n', (size_t)fp->_r);
    size_t left = nl ? (size_t)(nl - p) + 1 : (size_t)fp->_r;

    while (left && n > 1) {
      size_t r = mbrtowc(d, p, left, x->mbs);

      if (r == INVALID) {
        funlockfile(fp);
        return NULL;
      }

      cut = r == INCOMPLETE;
      if (cut) {
        p += left;
        break;
      }

      r = r ? r : 1;
      p += r;
      left -= r;
      d++;
      n--;
    }

    fp->_r -= (int)(p - (const char*)fp->_p);
    fp->_p = (unsigned char*)p;
  }

  funlockfile(fp);
  if (d == s || cut)
    return NULL;
  *d = 0;
  return s;
}

/* The line stays valid until the next call on the stream. */
wchar* fgetwln(FILE* fp, size_t* len) {
  struct mrun_fx* x = MRUN_FX(fp);
  size_t n = 0;
  wchar* line;
  int c = 0;

  flockfile(fp);
  MRUN_ORIENT(fp, 1);

  while (c != '\n') {
    c = get_wc(fp);
    if (c == WEOF_)
      break;

    if (n == x->wline_size) {
      size_t cap = n ? 2 * n : 128;
      wchar* p = realloc(x->wline, cap * sizeof *p);

      if (!p) {
        errno = ENOMEM;
        n = 0;
        break;
      }

      x->wline = p;
      x->wline_size = cap;
    }

    x->wline[n++] = c;
  }

  line = n ? x->wline : NULL;
  funlockfile(fp);
  *len = n;
  return line;
}

/* ---- output ---- */

/* The stream is locked. 0, or -1 with the error flag set. */
static int put_wcs(FILE* fp, const wchar* s, size_t n) {
  char buf[256];
  size_t i, len = 0;
  int r = 0;

  MRUN_ORIENT(fp, 1);

  for (i = 0; i < n; i++) {
    size_t k = wcrtomb(buf + len, s[i], 0);

    if (k == INVALID) {
      fp->_flags |= __SERR;
      r = -1;
      break;
    }

    len += k;

    if (len > sizeof buf - 8) {
      if (fwrite(buf, 1, len, fp) != len)
        return -1;
      len = 0;
    }
  }

  return fwrite(buf, 1, len, fp) == len ? r : -1;
}

int fputwc(wchar c, FILE* fp) {
  int r;

  flockfile(fp);
  r = put_wcs(fp, &c, 1) ? WEOF_ : c;
  funlockfile(fp);
  return r;
}

int putwc(wchar c, FILE* fp) {
  return fputwc(c, fp);
}

int putwchar(wchar c) {
  return fputwc(c, stdout);
}

/* As in the BSD libc, a string with a character that the locale cannot encode is not written at all. */
int fputws(const wchar* s, FILE* fp) {
  char buf[8];
  size_t n;
  int r;

  for (n = 0; s[n]; n++) {
    if (wcrtomb(buf, s[n], 0) == INVALID)
      return -1;
  }

  flockfile(fp);
  r = put_wcs(fp, s, n);
  funlockfile(fp);
  return r;
}

/* ---- formatted output ---- */

struct wsink {
  FILE* fp;
  int failed;
};

static void wsink_put(void* ctx, const wchar* s, size_t n) {
  struct wsink* k = ctx;

  if (!k->failed && put_wcs(k->fp, s, n))
    k->failed = 1;
}

int vfwprintf(FILE* fp, const wchar* f, va_list ap) {
  struct wsink k = {fp, 0};
  int r;

  flockfile(fp);
  MRUN_ORIENT(fp, 1);
  r = __mrun_vwformat(wsink_put, &k, f, ap);
  if (r < 0 && errno == EILSEQ)
    fp->_flags |= __SERR;
  if (k.failed || (fp->_flags & __SERR))
    r = -1;
  funlockfile(fp);
  return r;
}

int vwprintf(const wchar* f, va_list ap) {
  return vfwprintf(stdout, f, ap);
}

struct wbuf {
  wchar* s;
  size_t size, len;
  int ended, bad; /* ended: a NUL was written, which ends the result */
};

static void wbuf_put(void* ctx, const wchar* s, size_t n) {
  struct wbuf* b = ctx;
  char mb[8];
  size_t i;

  for (i = 0; i < n && !b->bad; i++) {
    /* As on Darwin, which formats into a multibyte string and converts it back: a character that the locale cannot
       encode fails. */
    if (wcrtomb(mb, s[i], 0) == INVALID) {
      b->bad = 1;
    } else if (!b->ended) {
      if (!s[i]) {
        b->ended = 1;
        continue;
      }

      if (b->len + 1 < b->size)
        b->s[b->len] = s[i];
      b->len++;
    }
  }
}

int vswprintf(wchar* s, size_t n, const wchar* f, va_list ap) {
  struct wbuf b = {s, n, 0, 0, 0}, dry = {0, 0, 0, 0, 0};
  va_list again;
  int r;

  if (!n) {
    errno = EINVAL;
    return -1;
  }

  /* As on Darwin, a call that cannot encode its output leaves s as it was: format once without storing. */
  va_copy(again, ap);
  r = __mrun_vwformat(wbuf_put, &dry, f, again);
  va_end(again);

  if (r < 0)
    return -1;

  if (dry.bad) {
    errno = EILSEQ;
    return -1;
  }

  r = __mrun_vwformat(wbuf_put, &b, f, ap);
  s[b.len < n ? b.len : n - 1] = 0;

  if (r < 0)
    return -1;

  if (b.len >= n) {
    errno = EOVERFLOW;
    return -1;
  }

  return r;
}

#define VARIADIC(last, call)                                                                                           \
  va_list ap;                                                                                                          \
  int r;                                                                                                               \
  va_start(ap, last);                                                                                                  \
  r = call;                                                                                                            \
  va_end(ap);                                                                                                          \
  return r

int fwprintf(FILE* fp, const wchar* f, ...) {
  VARIADIC(f, vfwprintf(fp, f, ap));
}

int wprintf(const wchar* f, ...) {
  VARIADIC(f, vfwprintf(stdout, f, ap));
}

int swprintf(wchar* s, size_t n, const wchar* f, ...) {
  VARIADIC(f, vswprintf(s, n, f, ap));
}

/* ---- formatted input ---- */

/* As on Darwin, the _l variants accept the decimal point of the current locale and convert with that of theirs. */
static char current_radix(void) {
  return mrun_radix(MRUN_CURRENT_LOCALE)[0];
}

static int scan_stream(FILE* fp, const wchar* f, va_list ap, char radix) {
  int r;

  flockfile(fp);
  MRUN_ORIENT(fp, 1);
  r = __mrun_vfwscanf(fp, f, ap, fgetwc, ungetwc, radix);
  funlockfile(fp);
  return r;
}

int vfwscanf(FILE* fp, const wchar* f, va_list ap) {
  return scan_stream(fp, f, ap, current_radix());
}

int vwscanf(const wchar* f, va_list ap) {
  return vfwscanf(stdin, f, ap);
}

/* Darwin converts the whole input to multibyte characters first: a character that the locale cannot encode fails. */
static int scan_string(const wchar* s, const wchar* f, va_list ap, char radix) {
  const wchar* p;
  char buf[8];

  for (p = s; *p; p++) {
    if (wcrtomb(buf, *p, 0) == INVALID)
      return EOF;
  }

  return __mrun_vswscanf(s, f, ap, radix);
}

int vswscanf(const wchar* s, const wchar* f, va_list ap) {
  return scan_string(s, f, ap, current_radix());
}

int fwscanf(FILE* fp, const wchar* f, ...) {
  VARIADIC(f, vfwscanf(fp, f, ap));
}

int wscanf(const wchar* f, ...) {
  VARIADIC(f, vfwscanf(stdin, f, ap));
}

int swscanf(const wchar* s, const wchar* f, ...) {
  VARIADIC(f, vswscanf(s, f, ap));
}

/* ---- a stream on a wide string in memory ---- */

struct wmem {
  wchar** bufp;
  size_t* sizep;
  wchar* buf;
  size_t len, pos, cap; /* in wide characters */
  unsigned mbs[4];
};

static void wmem_publish(struct wmem* m) {
  *m->bufp = m->buf;
  *m->sizep = m->pos < m->len ? m->pos : m->len;
}

/* The bytes of the stream become wide characters again. */
static int wmem_write(void* c, const char* b, int n) {
  struct wmem* m = c;
  size_t need = m->pos + (size_t)n + 1;
  int i = 0;

  if (need > m->cap) {
    size_t cap = m->cap * 2 > need ? m->cap * 2 : need;
    wchar* p = realloc(m->buf, cap * sizeof *p);

    if (!p) {
      errno = ENOMEM;
      return -1;
    }

    m->buf = p;
    m->cap = cap;
  }

  while (i < n) {
    wchar wc;
    size_t r = mbrtowc(&wc, b + i, (size_t)(n - i), m->mbs);

    if (r == INVALID)
      return -1;
    if (r == INCOMPLETE)
      break;

    if (m->pos > m->len)
      memset(m->buf + m->len, 0, (m->pos - m->len) * sizeof *m->buf);
    m->buf[m->pos++] = wc;
    if (m->pos > m->len)
      m->len = m->pos;
    i += r ? (int)r : 1;
  }

  m->buf[m->len] = 0;
  wmem_publish(m);
  return n;
}

static fpos_t wmem_seek(void* c, fpos_t off, int whence) {
  struct wmem* m = c;
  fpos_t base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? (fpos_t)m->pos : (fpos_t)m->len;

  if (base + off < 0 || (uint64_t)(base + off) >= SIZE_MAX / sizeof(wchar)) {
    errno = EINVAL;
    return -1;
  }

  if (off || whence != SEEK_CUR)
    memset(m->mbs, 0, sizeof m->mbs);
  m->pos = (size_t)(base + off);
  wmem_publish(m);
  return base + off;
}

static int wmem_close(void* c) {
  wmem_publish(c);
  free(c);
  return 0;
}

FILE* open_wmemstream(wchar** bufp, size_t* sizep) {
  struct wmem* m;
  FILE* fp;

  if (!bufp || !sizep) {
    errno = EINVAL;
    return NULL;
  }

  m = calloc(1, sizeof *m);

  if (!m) {
    errno = ENOMEM;
    return NULL;
  }

  m->buf = calloc(16, sizeof *m->buf);
  fp = m->buf ? mrun_stdio_alloc() : NULL;

  if (!fp) {
    free(m->buf);
    free(m);
    errno = ENOMEM;
    return NULL;
  }

  m->cap = 16;
  m->bufp = bufp;
  m->sizep = sizep;
  wmem_publish(m);
  fp->_flags = __SWR;
  fp->_cookie = m;
  fp->_write = wmem_write;
  fp->_seek = wmem_seek;
  fp->_close = wmem_close;
  MRUN_ORIENT(fp, 1);
  return fp;
}

/* ---- the *_l variants ---- */

int fgetwc_l(FILE* fp, void* loc) {
  WITH(loc, fgetwc(fp));
}

int getwc_l(FILE* fp, void* loc) {
  WITH(loc, fgetwc(fp));
}

int getwchar_l(void* loc) {
  WITH(loc, fgetwc(stdin));
}

int fputwc_l(wchar c, FILE* fp, void* loc) {
  WITH(loc, fputwc(c, fp));
}

int putwc_l(wchar c, FILE* fp, void* loc) {
  WITH(loc, fputwc(c, fp));
}

int putwchar_l(wchar c, void* loc) {
  WITH(loc, fputwc(c, stdout));
}

int ungetwc_l(int c, FILE* fp, void* loc) {
  WITH(loc, ungetwc(c, fp));
}

wchar* fgetws_l(wchar* s, int n, FILE* fp, void* loc) {
  WITH(loc, fgetws(s, n, fp));
}

wchar* fgetwln_l(FILE* fp, size_t* len, void* loc) {
  WITH(loc, fgetwln(fp, len));
}

int fputws_l(const wchar* s, FILE* fp, void* loc) {
  WITH(loc, fputws(s, fp));
}

int vfwprintf_l(FILE* fp, void* loc, const wchar* f, va_list ap) {
  WITH(loc, vfwprintf(fp, f, ap));
}

int vwprintf_l(void* loc, const wchar* f, va_list ap) {
  WITH(loc, vfwprintf(stdout, f, ap));
}

int vswprintf_l(wchar* s, size_t n, void* loc, const wchar* f, va_list ap) {
  WITH(loc, vswprintf(s, n, f, ap));
}

int fwprintf_l(FILE* fp, void* loc, const wchar* f, ...) {
  VARIADIC(f, vfwprintf_l(fp, loc, f, ap));
}

int wprintf_l(void* loc, const wchar* f, ...) {
  VARIADIC(f, vfwprintf_l(stdout, loc, f, ap));
}

int swprintf_l(wchar* s, size_t n, void* loc, const wchar* f, ...) {
  VARIADIC(f, vswprintf_l(s, n, loc, f, ap));
}

int vfwscanf_l(FILE* fp, void* loc, const wchar* f, va_list ap) {
  char radix = current_radix();
  WITH(loc, scan_stream(fp, f, ap, radix));
}

int vwscanf_l(void* loc, const wchar* f, va_list ap) {
  char radix = current_radix();
  WITH(loc, scan_stream(stdin, f, ap, radix));
}

int vswscanf_l(const wchar* s, void* loc, const wchar* f, va_list ap) {
  char radix = current_radix();
  WITH(loc, scan_string(s, f, ap, radix));
}

int fwscanf_l(FILE* fp, void* loc, const wchar* f, ...) {
  VARIADIC(f, vfwscanf_l(fp, loc, f, ap));
}

int wscanf_l(void* loc, const wchar* f, ...) {
  VARIADIC(f, vfwscanf_l(stdin, loc, f, ap));
}

int swscanf_l(const wchar* s, void* loc, const wchar* f, ...) {
  VARIADIC(f, vswscanf_l(s, loc, f, ap));
}
