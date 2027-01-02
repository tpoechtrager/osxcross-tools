/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The printf family; the formatting is in vformat.c.
   tools/split-libc.py cuts one unit per global function out of this file. */
#include "../libc-shared.h"

/* The output of the printf family: a buffer, or a stream (buf == NULL, fp != NULL), or only a count
   (buf == NULL, fp == NULL). */
static void sink_flush(struct sink* s) {
  if (!s->buf && s->fp && s->ntmp)
    fwrite(s->tmp, 1, (size_t)s->ntmp, s->fp);
  s->ntmp = 0;
}

static void sink_put(void* ctx, const char* p, size_t n) {
  struct sink* s = ctx;
  size_t i;

  if (!s->buf && !s->fp) {
    s->pos += n;
    return;
  }

  for (i = 0; i < n; i++) {
    if (s->buf) {
      if (s->pos + 1 < s->size)
        s->buf[s->pos] = p[i];
    } else {
      if (s->ntmp == (int)sizeof s->tmp)
        sink_flush(s);
      s->tmp[s->ntmp++] = p[i];
    }

    s->pos++;
  }
}

/* libc/stdio/vformat.c */
extern int __mrun_vformat(void (*)(void*, const char*, size_t), void*, const char*, va_list);

static int vformat(struct sink* s, const char* f, va_list ap) {
  return __mrun_vformat(sink_put, s, f, ap);
}

int vfprintf(FILE* fp, const char* f, va_list ap) {
  struct sink s;
  int r;
  s.buf = 0;
  s.size = s.pos = 0;
  s.ntmp = 0;
  s.fp = fp;
  flockfile(fp); /* the output of one call stays together */
  r = vformat(&s, f, ap);
  sink_flush(&s);
  r = ferror(fp) ? EOF : r; /* the error flag is sticky, as in the BSD libc */
  funlockfile(fp);
  return r;
}

int vprintf(const char* f, va_list ap) {
  return vfprintf(stdout, f, ap);
}

int vsnprintf(char* b, size_t n, const char* f, va_list ap) {
  struct sink s;
  int r;
  s.buf = b;
  s.size = n;
  s.pos = 0;
  s.ntmp = 0;
  s.fp = NULL;
  r = vformat(&s, f, ap);

  if (n && b)
    b[s.pos < n ? s.pos : n - 1] = 0;
  return r;
}

int vsprintf(char* b, const char* f, va_list ap) {
  return vsnprintf(b, (size_t)-1 >> 1, f, ap);
}

int printf(const char* f, ...) {
  va_list ap;
  int r;
  va_start(ap, f);
  r = vfprintf(stdout, f, ap);
  va_end(ap);
  return r;
}

int fprintf(FILE* fp, const char* f, ...) {
  va_list ap;
  int r;
  va_start(ap, f);
  r = vfprintf(fp, f, ap);
  va_end(ap);
  return r;
}

int sprintf(char* b, const char* f, ...) {
  va_list ap;
  int r;
  va_start(ap, f);
  r = vsnprintf(b, (size_t)-1 >> 1, f, ap);
  va_end(ap);
  return r;
}

int snprintf(char* b, size_t n, const char* f, ...) {
  va_list ap;
  int r;
  va_start(ap, f);
  r = vsnprintf(b, n, f, ap);
  va_end(ap);
  return r;
}

int __vsnprintf_chk(char* b, size_t n, int fl, size_t os, const char* f, va_list ap) {
  (void)fl;
  (void)os;
  return vsnprintf(b, n, f, ap);
}

int __vsprintf_chk(char* b, int fl, size_t os, const char* f, va_list ap) {
  (void)fl;
  (void)os;
  return vsprintf(b, f, ap);
}

int __snprintf_chk(char* b, size_t n, int fl, size_t os, const char* f, ...) {
  va_list ap;
  int r;
  (void)fl;
  (void)os;
  va_start(ap, f);
  r = vsnprintf(b, n, f, ap);
  va_end(ap);
  return r;
}

int __sprintf_chk(char* b, int fl, size_t os, const char* f, ...) {
  va_list ap;
  int r;
  (void)fl;
  (void)os;
  va_start(ap, f);
  r = vsprintf(b, f, ap);
  va_end(ap);
  return r;
}
