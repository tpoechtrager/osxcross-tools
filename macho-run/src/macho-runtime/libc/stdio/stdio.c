/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Standard I/O on streams (FILE), in the manner of the BSD stdio of Darwin: a buffer per stream, the byte
   counts _r and _w that the inline getc and putc of <stdio.h> use, and read, write, seek and close
   operations on a cookie. A stream locks itself (flockfile, recursive); fflush(NULL) and exit walk the list
   of all streams. Not here: getline, popen, memory streams, funopen (stdio-extra.c) and the formatted I/O. */
#include <mrun-fork.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include "mrunstdio.h"

extern void mrun_lock(volatile int* lock);
extern void mrun_unlock(volatile int* lock);
extern unsigned long mrun_tself(void); /* pthread-stubs.c */
size_t strnlen(const char*, size_t);

#define BUF_SIZE 4096
#define HASUB(fp) ((fp)->_ub._base != NULL)
#define FREEUB(fp) \
  do {                                                  \
    if ((fp)->_ub._base != (fp)->_ubuf)                 \
      free((fp)->_ub._base);                            \
    (fp)->_ub._base = NULL;                             \
  } while (0)

/* ---- operations on a descriptor ---- */

/* read, write, lseek and close set errno (libc/file/file-fs.c). Should one of them fail without it, the operations set
   a likely value, so that a program that looks at errno after a failed stdio call gets one. A successful operation
   leaves errno alone, as on Darwin. */
static int fd_read(void* c, char* b, int n) {
  int r, err = errno;

  errno = 0;
  r = (int)read(((FILE*)c)->_file, b, (size_t)n);

  if (r < 0 && !errno)
    errno = EIO;
  else if (r >= 0)
    errno = err;
  return r;
}

static int fd_write(void* c, const char* b, int n) {
  FILE* fp = c;
  int r, err = errno;

  if (MRUN_FX(fp)->append)
    lseek(fp->_file, 0, SEEK_END);
  errno = 0;
  r = (int)write(fp->_file, b, (size_t)n);

  if (r < 0 && !errno)
    errno = EIO;
  else if (r >= 0)
    errno = err;
  return r;
}

/* The descriptor is not open, cannot seek (a pipe or a terminal), or the offset is not valid. */
static int seek_errno(int fd) {
  char c;

  if (read(fd, &c, 0) < 0)
    return EBADF;
  return lseek(fd, 0, SEEK_CUR) < 0 ? ESPIPE : EINVAL;
}

static fpos_t fd_seek(void* c, fpos_t off, int whence) {
  int fd = ((FILE*)c)->_file;
  fpos_t r;
  int err = errno;

  errno = 0;
  r = lseek(fd, off, whence);

  if (r < 0 && !errno)
    errno = seek_errno(fd);
  else if (r >= 0)
    errno = err;
  return r;
}

static int fd_close(void* c) {
  int r, err = errno;

  errno = 0;
  r = close(((FILE*)c)->_file);

  if (r < 0 && !errno)
    errno = EBADF;
  else if (r >= 0)
    errno = err;
  return r;
}

/* ---- the streams and their list ---- */

#define STD(n, fl)                                                                                         \
  {                                                                                                        \
    .f = {._file = n, ._flags = fl, ._cookie = &mrun_std[n].f, ._close = fd_close, ._read = fd_read,       \
          ._seek = fd_seek, ._write = fd_write, ._extra = (struct __sFILEX*)&mrun_std[n].x},              \
    .x = {.is_std = 1, .fp = &mrun_std[n].f, .next = n < 2 ? &mrun_std[n + 1].x : NULL},                   \
  }

static struct mrun_file mrun_std[3] = {STD(0, __SRD), STD(1, __SWR), STD(2, __SWR | __SNBF)};
FILE* __stdinp = &mrun_std[0].f;
FILE* __stdoutp = &mrun_std[1].f;
FILE* __stderrp = &mrun_std[2].f;

/* The list has a lock of its own. A thread that holds a stream may take it (fopen after flockfile), so a thread that
   holds it never waits for a stream and calls no function of a stream. */
static struct mrun_fx* list = &mrun_std[0].x;
static volatile int list_lock;
MRUN_FORK_LOCK(list_lock, MRUN_RANK_LIST);

FILE* mrun_stdio_alloc(void) {
  struct mrun_file* s = calloc(1, sizeof *s);

  if (!s)
    return NULL;
  s->f._file = -1;
  s->f._extra = (struct __sFILEX*)&s->x;
  s->x.fp = &s->f;
  mrun_lock(&list_lock);
  s->x.next = list;
  list = &s->x;
  mrun_unlock(&list_lock);
  return &s->f;
}

static void unlist(struct mrun_fx* x) {
  struct mrun_fx** p;

  for (p = &list; *p; p = &(*p)->next) {
    if (*p == x) {
      *p = x->next;
      break;
    }
  }
}

void mrun_stdio_discard(FILE* fp) {
  struct mrun_fx* x = MRUN_FX(fp);

  mrun_lock(&list_lock);

  if (x->refs) {
    x->closed = 1;
    fp = NULL;
  } else {
    unlist(x);
  }

  mrun_unlock(&list_lock);
  free(fp);
}

/* A walk over the streams that have all of FLAGS set, without the lock of the list in between: the stream after X, or
   the first one for NULL. The walk holds a reference to the stream, which the next call gives back; the caller locks
   the stream and looks at the flags again. */
static struct mrun_fx* next_stream(struct mrun_fx* x, int flags) {
  struct mrun_fx* n;
  FILE* dead = NULL;

  mrun_lock(&list_lock);

  for (n = x ? x->next : list; n; n = n->next) {
    if (!n->closed && (n->fp->_flags & flags) == flags) {
      n->refs++;
      break;
    }
  }

  if (x && --x->refs == 0 && x->closed) {
    unlist(x);
    dead = x->fp;
  }

  mrun_unlock(&list_lock);
  free(dead);
  return n;
}

FILE* mrun_stdio_new(int fd, int sflags, int oflags) {
  FILE* fp = mrun_stdio_alloc();

  if (!fp)
    return NULL;
  fp->_file = (short)fd;
  fp->_flags = (short)sflags;
  fp->_cookie = fp;
  fp->_read = fd_read;
  fp->_write = fd_write;
  fp->_seek = fd_seek;
  fp->_close = fd_close;
  fp->_blksize = 0;
  (void)oflags;
  return fp;
}

/* ---- locking ---- */

void flockfile(FILE* fp) {
  struct mrun_fx* x = MRUN_FX(fp);
  unsigned long me = mrun_tself();

  if (x->owner == me) {
    x->depth++;
    return;
  }

  mrun_lock(&x->lk);
  x->owner = me;
  x->depth = 1;
}

/* The child of fork (fork.c): the streams that other threads had locked are free. The walks of other threads are gone;
   a walk of this thread, which called fork in a function of a stream, has locked its stream. */
void mrun_stdio_after_fork(void) {
  unsigned long me = mrun_tself();

  for (struct mrun_fx *x = list, *next; x; x = next) {
    next = x->next;

    if (x->owner != me) {
      x->owner = 0;
      x->depth = 0;
      x->lk = 0;
      x->refs = 0;
      if (x->closed)
        mrun_stdio_discard(x->fp);
    }
  }
}

int ftrylockfile(FILE* fp) {
  struct mrun_fx* x = MRUN_FX(fp);
  unsigned long me = mrun_tself();
  int free_ = 0;

  if (x->owner == me) {
    x->depth++;
    return 0;
  }

  if (!__atomic_compare_exchange_n(&x->lk, &free_, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
    return 1;
  x->owner = me;
  x->depth = 1;
  return 0;
}

void funlockfile(FILE* fp) {
  struct mrun_fx* x = MRUN_FX(fp);

  if (--x->depth == 0) {
    x->owner = 0;
    mrun_unlock(&x->lk);
  }
}

/* ---- buffers and modes ---- */

/* The inline putc counts _w down from the free space (fully buffered), or from 0 down to _lbfsize = -size (line
   buffered: only a newline is a reason to call __swbuf), or does not count at all (_w and _lbfsize are 0, so
   every character goes to __swbuf). */
static void set_w(FILE* fp) {
  if (!(fp->_flags & __SWR) || (fp->_flags & __SNBF)) {
    fp->_w = 0;
    fp->_lbfsize = 0;
  } else if (fp->_flags & __SLBF) {
    fp->_lbfsize = -fp->_bf._size;
    fp->_w = -(int)(fp->_p - fp->_bf._base);
  } else {
    fp->_lbfsize = 0;
    fp->_w = fp->_bf._size - (int)(fp->_p - fp->_bf._base);
  }
}

static void makebuf(FILE* fp) {
  unsigned char* b = NULL;

  if (!(fp->_flags & __SNBF)) {
    int err = errno, tty = fp->_file >= 0 && isatty(fp->_file);

    errno = err;
    b = malloc(BUF_SIZE);

    if (b) {
      fp->_flags |= __SMBF;
      fp->_bf._base = b;
      fp->_bf._size = BUF_SIZE;

      if (tty)
        fp->_flags |= __SLBF;
      return;
    }
  }

  fp->_flags |= __SNBF;
  fp->_bf._base = fp->_nbuf;
  fp->_bf._size = 1;
}

static void freebuf(FILE* fp) {
  if (fp->_flags & __SMBF)
    free(fp->_bf._base);
  fp->_bf._base = NULL;
  fp->_bf._size = 0;
  fp->_flags &= ~__SMBF;
  fp->_p = NULL;
  fp->_r = 0;
  fp->_w = 0;
  fp->_lbfsize = 0;
}

int mrun_stdio_mode(const char* mode, int* oflags, int* sflags) {
  int o, s, x = 0; /* 'b' and 'e' need nothing: the loader opens every descriptor with O_CLOEXEC */

  switch (*mode++) {
    case 'r':
      s = __SRD;
      o = O_RDONLY;
      break;
    case 'w':
      s = __SWR;
      o = O_WRONLY | O_CREAT | O_TRUNC;
      break;
    case 'a':
      s = __SWR;
      o = O_WRONLY | O_CREAT | O_APPEND;
      break;
    default:
      errno = EINVAL;
      return -1;
  }

  for (; *mode && *mode != ','; mode++) {
    if (*mode == '+') {
      o = (o & ~O_ACCMODE) | O_RDWR;
      s = __SRW;
    } else if (*mode == 'x') {
      x = 1;
    }
  }

  if (x) {
    if (!(o & O_CREAT)) { /* "x" needs a mode that creates the file */
      errno = EINVAL;
      return -1;
    }

    o |= O_EXCL;
  }

  *oflags = o;
  *sflags = s;
  return 0;
}

/* ---- reading ---- */

static void flush_line_buffered(FILE* except);
static int sflush(FILE* fp);

/* Called with _r <= 0: fill the buffer, or bring back the data that ungetc has put aside. */
int __srefill(FILE* fp) {
  int n;

  MRUN_ORIENT(fp, -1);
  fp->_r = 0;

  if (!(fp->_flags & __SRD)) {
    if (!(fp->_flags & __SRW)) {
      errno = EBADF;
      fp->_flags |= __SERR;
      return EOF;
    }

    if (fp->_flags & __SWR) {
      if (sflush(fp))
        return EOF;
      fp->_flags &= ~__SWR;
      fp->_w = 0;
      fp->_lbfsize = 0;
    }

    fp->_flags |= __SRD;
  } else if (HASUB(fp)) {
    FREEUB(fp);

    if ((fp->_r = fp->_ur) != 0) {
      fp->_p = MRUN_FX(fp)->up;
      return 0;
    }
  }

  if (!fp->_bf._base)
    makebuf(fp);
  fp->_p = fp->_bf._base;

  /* A program that prompts and then reads wants its prompt to be seen. */
  if (fp->_flags & (__SLBF | __SNBF))
    flush_line_buffered(fp);

  if (!fp->_read) {
    errno = EBADF;
    fp->_flags |= __SERR;
    return EOF;
  }

  do
    n = fp->_read(fp->_cookie, (char*)fp->_bf._base, fp->_bf._size);
  while (n < 0 && errno == EINTR);

  if (n <= 0) {
    fp->_flags |= n == 0 ? __SEOF : __SERR;
    return EOF;
  }

  fp->_r = n;
  return 0;
}

int __srget(FILE* fp) {
  if (__srefill(fp) == 0) {
    fp->_r--;
    return *fp->_p++;
  }

  return EOF;
}

int fgetc(FILE* fp) {
  int c;

  flockfile(fp);
  c = __sgetc(fp);
  funlockfile(fp);
  return c;
}

#undef getc_unlocked
#undef getchar_unlocked
#undef putc_unlocked
#undef putchar_unlocked
#undef feof_unlocked
#undef ferror_unlocked
#undef clearerr_unlocked
#undef fileno_unlocked

int getc(FILE* fp) {
  return fgetc(fp);
}

int getc_unlocked(FILE* fp) {
  return __sgetc(fp);
}

int getchar_unlocked(void) {
  return __sgetc(stdin);
}

int ungetc(int c, FILE* fp) {
  struct mrun_fx* x = MRUN_FX(fp);

  if (c == EOF)
    return EOF;
  flockfile(fp);
  MRUN_ORIENT(fp, -1);

  if (!(fp->_flags & __SRD)) {
    /* Only a stream that is open for update can switch to reading, and not one that has never been used. */
    if (!(fp->_flags & __SRW)) {
      funlockfile(fp);
      return EOF;
    }

    if (fp->_flags & __SWR) {
      if (sflush(fp)) {
        funlockfile(fp);
        return EOF;
      }

      fp->_flags &= ~__SWR;
      fp->_w = 0;
      fp->_lbfsize = 0;
    }

    fp->_flags |= __SRD;
    fp->_r = 0;
    fp->_p = fp->_bf._base;
  }

  c = (unsigned char)c;

  if (HASUB(fp)) { /* already pushing back: go on */
    if (fp->_r >= fp->_ub._size) {
      int i = fp->_ub._size;
      unsigned char* p;

      if (fp->_ub._base == fp->_ubuf) { /* a bigger buffer, the characters at its end */
        p = malloc(BUFSIZ);

        if (!p) {
          funlockfile(fp);
          return EOF;
        }

        memcpy(p + BUFSIZ - sizeof fp->_ubuf, fp->_ubuf, sizeof fp->_ubuf);
        fp->_ub._base = p;
        fp->_ub._size = BUFSIZ;
        fp->_p = p + BUFSIZ - sizeof fp->_ubuf;
      } else {
        p = realloc(fp->_ub._base, (size_t)i << 1);

        if (!p) {
          funlockfile(fp);
          return EOF;
        }

        memcpy(p + i, p, (size_t)i);
        fp->_p = p + i;
        fp->_ub._base = p;
        fp->_ub._size = i << 1;
      }
    }

    *--fp->_p = (unsigned char)c;
    fp->_r++;
    funlockfile(fp);
    return c;
  }

  fp->_flags &= ~__SEOF;

  /* Back up in the buffer, unless that would change the character: then the buffer no longer shows the file. */
  if (fp->_bf._base && fp->_p > fp->_bf._base && fp->_p[-1] == c) {
    fp->_p--;
    fp->_r++;
    funlockfile(fp);
    return c;
  }

  fp->_ur = fp->_r;
  x->up = fp->_p;
  fp->_ub._base = fp->_ubuf;
  fp->_ub._size = sizeof fp->_ubuf;
  fp->_ubuf[sizeof fp->_ubuf - 1] = (unsigned char)c;
  fp->_p = &fp->_ubuf[sizeof fp->_ubuf - 1];
  fp->_r = 1;
  funlockfile(fp);
  return c;
}

size_t fread(void* ptr, size_t size, size_t count, FILE* fp) {
  unsigned char* d = ptr;
  size_t resid, total;

  if (!size || !count)
    return 0;

  if (count > (size_t)-1 / size) {
    errno = EINVAL;
    flockfile(fp);
    fp->_flags |= __SERR;
    funlockfile(fp);
    return 0;
  }

  resid = total = size * count;
  flockfile(fp);
  MRUN_ORIENT(fp, -1);

  while (resid > 0) {
    int n = fp->_r;

    if (n > 0) {
      if ((size_t)n > resid)
        n = (int)resid;
      memcpy(d, fp->_p, (size_t)n);
      fp->_p += n;
      fp->_r -= n;
      d += n;
      resid -= (size_t)n;
      continue;
    }

    /* Nothing buffered and a request that is as big as the buffer: read into the caller's memory. */
    if ((fp->_flags & __SRD) && !HASUB(fp) && fp->_bf._base && resid >= (size_t)fp->_bf._size && fp->_read) {
      size_t want = resid < (size_t)INT_MAX ? resid : (size_t)INT_MAX;

      fp->_r = 0;
      if (fp->_flags & (__SLBF | __SNBF))
        flush_line_buffered(fp);

      do
        n = fp->_read(fp->_cookie, (char*)d, (int)want);
      while (n < 0 && errno == EINTR);

      if (n <= 0) {
        fp->_flags |= n == 0 ? __SEOF : __SERR;
        break;
      }

      d += n;
      resid -= (size_t)n;
      continue;
    }

    if (__srefill(fp))
      break;
  }

  funlockfile(fp);
  return (total - resid) / size;
}

char* fgets(char* s, int n, FILE* fp) {
  char* d = s;

  if (n <= 0) {
    errno = EINVAL;
    return NULL;
  }

  flockfile(fp);
  MRUN_ORIENT(fp, -1);
  n--;

  while (n > 0) {
    int len;
    unsigned char* nl;

    if (fp->_r <= 0 && __srefill(fp)) {
      if (d == s) { /* nothing read: EOF or error */
        funlockfile(fp);
        return NULL;
      }

      break;
    }

    len = fp->_r < n ? fp->_r : n;
    nl = memchr(fp->_p, '\n', (size_t)len);

    if (nl)
      len = (int)(nl - fp->_p) + 1;
    memcpy(d, fp->_p, (size_t)len);
    fp->_p += len;
    fp->_r -= len;
    d += len;
    n -= len;

    if (nl)
      break;
  }

  *d = 0;
  funlockfile(fp);
  return s;
}

/* ---- writing ---- */

static int sflush(FILE* fp) {
  unsigned char* p = fp->_bf._base;
  int n, t;

  if (!(fp->_flags & __SWR) || !p)
    return 0;
  n = (int)(fp->_p - p);
  fp->_p = p;
  set_w(fp);

  while (n > 0) {
    t = fp->_write(fp->_cookie, (const char*)p, n);

    if (t < 0 && errno == EINTR)
      continue;

    if (t <= 0) {
      fp->_flags |= __SERR;

      /* As on Darwin, what is left stays in the buffer for the next flush (EAGAIN) and fclose reports the error. */
      if (!(fp->_flags & __SNBF)) {
        int e = errno;

        memmove(fp->_bf._base, p, (size_t)n);
        fp->_p = fp->_bf._base + n;
        set_w(fp);
        errno = e;
      }

      return EOF;
    }

    p += t;
    n -= t;
  }

  return 0;
}

/* The stream is about to be written: leave read mode, make the buffer. */
static int wsetup(FILE* fp) {
  if (!(fp->_flags & __SWR)) {
    if (!(fp->_flags & __SRW)) {
      errno = EBADF;
      fp->_flags |= __SERR;
      return EOF;
    }

    if (fp->_flags & __SRD) {
      /* The descriptor is ahead of the stream by what is still in the buffer. */
      long back = (fp->_r > 0 ? fp->_r : 0) + (HASUB(fp) ? fp->_ur : 0);

      if (back && fp->_seek)
        fp->_seek(fp->_cookie, -back, SEEK_CUR);
      FREEUB(fp);
      fp->_flags &= ~(__SRD | __SEOF);
      fp->_r = 0;
    }

    fp->_flags |= __SWR;
    fp->_p = fp->_bf._base;
  }

  if (!fp->_bf._base) {
    makebuf(fp);
    fp->_p = fp->_bf._base;
  }

  set_w(fp);
  return 0;
}

/* Called by the inline putc when its count has run out; _w must be put right first. */
int __swbuf(int c, FILE* fp) {
  int n;

  MRUN_ORIENT(fp, -1);
  fp->_w = fp->_lbfsize;
  if (wsetup(fp))
    return EOF;
  c = (unsigned char)c;
  n = (int)(fp->_p - fp->_bf._base);

  if (n >= fp->_bf._size) {
    if (sflush(fp))
      return EOF;
    n = 0;
  }

  *fp->_p++ = (unsigned char)c;

  if (++n == fp->_bf._size || ((fp->_flags & __SLBF) && c == '\n') || (fp->_flags & __SNBF)) {
    if (sflush(fp))
      return EOF;
  } else {
    set_w(fp);
  }

  return c;
}

static int write_direct(FILE* fp, const char* p, size_t n, size_t* done) {
  while (n) {
    int t = fp->_write(fp->_cookie, p, n < (size_t)INT_MAX ? (int)n : INT_MAX);

    if (t < 0 && errno == EINTR)
      continue;

    if (t <= 0) {
      fp->_flags |= __SERR;
      return EOF;
    }

    p += t;
    n -= (size_t)t;
    *done += (size_t)t;
  }

  return 0;
}

/* Copy into the buffer, writing it out when it is full; a request that fills a whole empty buffer goes out
   directly. */
static int put_buffered(FILE* fp, const char* p, size_t n, size_t* done) {
  while (n) {
    size_t room = (size_t)fp->_bf._size - (size_t)(fp->_p - fp->_bf._base);

    if (room == 0 || (n >= (size_t)fp->_bf._size && fp->_p == fp->_bf._base)) {
      size_t before = *done;

      if (sflush(fp))
        return EOF;

      if (n >= (size_t)fp->_bf._size) {
        size_t wr = 0;
        int r = write_direct(fp, p, n, &wr);

        *done = before + wr;
        return r;
      }

      continue;
    }

    if (room > n)
      room = n;
    memcpy(fp->_p, p, room);
    fp->_p += room;
    p += room;
    n -= room;
    *done += room;
  }

  return 0;
}

/* Write n bytes with the stream locked; returns how many were taken. */
static size_t sfwrite(FILE* fp, const char* p, size_t n) {
  size_t done = 0;

  if (!n)
    return 0;
  if (wsetup(fp))
    return 0;

  if (fp->_flags & __SNBF) {
    write_direct(fp, p, n, &done);
    return done;
  }

  if (fp->_flags & __SLBF) {
    size_t i, upto = 0;

    for (i = n; i > 0; i--) {
      if (p[i - 1] == '\n') {
        upto = i;
        break;
      }
    }

    if (upto) { /* up to the last newline, then out */
      if (put_buffered(fp, p, upto, &done)) {
        set_w(fp);
        return done;
      }

      if (sflush(fp)) { /* what is still in the buffer does not count, so that the caller sees the error */
        size_t left = (size_t)(fp->_p - fp->_bf._base);

        return done > left ? done - left : 0;
      }

      p += upto;
      n -= upto;
    }
  }

  put_buffered(fp, p, n, &done);
  set_w(fp);
  return done;
}

size_t fwrite(const void* ptr, size_t size, size_t count, FILE* fp) {
  size_t n, done;

  if (!size || !count)
    return 0;

  if (count > (size_t)-1 / size) {
    errno = EINVAL;
    flockfile(fp);
    fp->_flags |= __SERR;
    funlockfile(fp);
    return 0;
  }

  n = size * count;
  flockfile(fp);
  MRUN_ORIENT(fp, -1);
  done = sfwrite(fp, ptr, n);
  funlockfile(fp);
  return done / size;
}

int fputc(int c, FILE* fp) {
  int r;

  flockfile(fp);
  r = __sputc(c, fp);
  funlockfile(fp);
  return r;
}

int putc(int c, FILE* fp) {
  return fputc(c, fp);
}

int putc_unlocked(int c, FILE* fp) {
  return __sputc(c, fp);
}

int putchar(int c) {
  return fputc(c, stdout);
}

int putchar_unlocked(int c) {
  return __sputc(c, stdout);
}

int fputs(const char* s, FILE* fp) {
  size_t n = strlen(s), done;

  flockfile(fp);
  MRUN_ORIENT(fp, -1);
  done = sfwrite(fp, s, n);
  funlockfile(fp);
  return done == n ? (int)n : EOF; /* Darwin returns the length, not 0 */
}

int puts(const char* s) {
  size_t n = strlen(s), done;
  int r = 0;

  flockfile(stdout);
  done = sfwrite(stdout, s, n);

  if (done != n || sfwrite(stdout, "\n", 1) != 1)
    r = EOF;
  funlockfile(stdout);
  return r == EOF ? EOF : '\n';
}

int putw(int w, FILE* fp) {
  return fwrite(&w, sizeof w, 1, fp) == 1 ? 0 : EOF;
}

int getw(FILE* fp) {
  int w;

  return fread(&w, sizeof w, 1, fp) == 1 ? w : EOF;
}

/* ---- flushing ---- */

/* Flush the line buffered streams that are written, except one. */
static void flush_line_buffered(FILE* except) {
  const int flags = __SLBF | __SWR;

  for (struct mrun_fx* x = next_stream(NULL, flags); x; x = next_stream(x, flags)) {
    FILE* fp = x->fp;

    /* Not a stream that another thread holds: it may wait for the one that this thread holds. */
    if (fp != except && !ftrylockfile(fp)) {
      sflush(fp);
      funlockfile(fp);
    }
  }
}

static int fflush_all(int locked) {
  int r = 0;

  for (struct mrun_fx* x = next_stream(NULL, __SWR); x; x = next_stream(x, __SWR)) {
    FILE* fp = x->fp;

    if (locked) {
      flockfile(fp);
      if (sflush(fp))
        r = EOF;
      funlockfile(fp);
    } else if (!ftrylockfile(fp)) { /* exit: a thread that holds a stream must not stop it */
      sflush(fp);
      funlockfile(fp);
    } else {
      sflush(fp);
    }
  }

  return r;
}

/* exit calls this after the atexit functions. */
void mrun_stdio_exit(void) {
  fflush_all(0);
}

int fflush(FILE* fp) {
  int r = 0;

  if (!fp)
    return fflush_all(1);
  flockfile(fp);

  if (fp->_flags & __SWR) {
    r = sflush(fp);
  } else if ((fp->_flags & __SRD) && fp->_seek) {
    /* Input: the descriptor goes to the position of the stream, if it can seek. */
    long back = (fp->_r > 0 ? fp->_r : 0) + (HASUB(fp) ? fp->_ur : 0);

    if (back && fp->_seek(fp->_cookie, -back, SEEK_CUR) >= 0) {
      FREEUB(fp);
      fp->_r = 0;
      fp->_p = fp->_bf._base;
    }
  }

  funlockfile(fp);
  return r;
}

int fpurge(FILE* fp) {
  flockfile(fp);
  FREEUB(fp);
  fp->_p = fp->_bf._base;
  fp->_r = 0;
  set_w(fp);
  funlockfile(fp);
  return 0;
}

/* ---- status ---- */

int feof(FILE* fp) {
  return (fp->_flags & __SEOF) != 0;
}

int ferror(FILE* fp) {
  return (fp->_flags & __SERR) != 0;
}

void clearerr(FILE* fp) {
  flockfile(fp); /* the other flags of the stream change with its lock held */
  fp->_flags &= ~(__SERR | __SEOF);
  funlockfile(fp);
}

int fileno(FILE* fp) {
  if (fp->_file < 0) {
    errno = EBADF;
    return -1;
  }

  return fp->_file;
}

/* fileno takes no lock. */
int fileno_unlocked(FILE* fp) {
  return fileno(fp);
}

/* ---- positions ---- */

/* The position of the stream: that of the descriptor, behind what is read ahead and ahead of what is not yet written. */
off_t ftello(FILE* fp) {
  off_t pos;

  flockfile(fp);

  if (!fp->_seek) {
    funlockfile(fp);
    errno = ESPIPE;
    return -1;
  }

  pos = fp->_seek(fp->_cookie, 0, SEEK_CUR);

  if (pos >= 0) {
    if (fp->_flags & __SWR) {
      pos += fp->_p - fp->_bf._base;
    } else if (fp->_flags & __SRD) {
      pos -= fp->_r > 0 ? fp->_r : 0;
      if (HASUB(fp))
        pos -= fp->_ur;
    }
  }

  funlockfile(fp);
  return pos;
}

long ftell(FILE* fp) {
  off_t pos = ftello(fp);

  if (pos > LONG_MAX) {
    errno = EOVERFLOW;
    return -1;
  }

  return (long)pos;
}

int fseeko(FILE* fp, off_t off, int whence) {
  off_t r;

  if (whence != SEEK_SET && whence != SEEK_CUR && whence != SEEK_END) {
    errno = EINVAL;
    return -1;
  }

  flockfile(fp);

  if (!fp->_seek) {
    funlockfile(fp);
    errno = ESPIPE;
    return -1;
  }

  if (whence == SEEK_CUR) { /* relative to the stream, not to the descriptor */
    off_t cur = fp->_seek(fp->_cookie, 0, SEEK_CUR);

    if (cur < 0) {
      funlockfile(fp);
      return -1;
    }

    if (fp->_flags & __SWR)
      cur += fp->_p - fp->_bf._base;
    else if (fp->_flags & __SRD) {
      cur -= fp->_r > 0 ? fp->_r : 0;
      if (HASUB(fp))
        cur -= fp->_ur;
    }

    off += cur;
    whence = SEEK_SET;
  }

  if ((fp->_flags & __SWR) && sflush(fp)) {
    funlockfile(fp);
    return -1;
  }

  r = fp->_seek(fp->_cookie, off, whence);

  if (r < 0) {
    funlockfile(fp);
    return -1;
  }

  FREEUB(fp);
  fp->_r = 0;
  fp->_p = fp->_bf._base;
  fp->_flags &= ~__SEOF;
  memset(MRUN_FX(fp)->mbs, 0, sizeof MRUN_FX(fp)->mbs); /* the bytes of a character cut off before */
  set_w(fp);
  funlockfile(fp);
  return 0;
}

int fseek(FILE* fp, long off, int whence) {
  return fseeko(fp, off, whence);
}

void rewind(FILE* fp) {
  flockfile(fp);
  fseeko(fp, 0, SEEK_SET);
  clearerr(fp);
  funlockfile(fp);
}

int fgetpos(FILE* fp, fpos_t* pos) {
  off_t o = ftello(fp);

  if (o < 0)
    return -1;
  *pos = o;
  return 0;
}

int fsetpos(FILE* fp, const fpos_t* pos) {
  return fseeko(fp, *pos, SEEK_SET);
}

/* ---- buffering ---- */

int setvbuf(FILE* fp, char* buf, int mode, size_t size) {
  int ret = 0;

  if (mode != _IONBF && mode != _IOLBF && mode != _IOFBF) {
    errno = EINVAL;
    return EOF;
  }

  flockfile(fp);

  /* What is buffered goes to the file or back to the descriptor, then the buffer is replaced. */
  if (fp->_flags & __SWR) {
    ret = sflush(fp);
  } else if ((fp->_flags & __SRD) && fp->_seek) {
    long back = (fp->_r > 0 ? fp->_r : 0) + (HASUB(fp) ? fp->_ur : 0);

    if (back)
      fp->_seek(fp->_cookie, -back, SEEK_CUR);
  }

  FREEUB(fp);
  freebuf(fp);
  fp->_flags &= ~(__SLBF | __SNBF);

  if (mode == _IONBF) {
    fp->_flags |= __SNBF;
    fp->_bf._base = fp->_nbuf;
    fp->_bf._size = 1;
  } else {
    if (!size)
      buf = NULL;

    if (!buf) {
      if (!size)
        size = BUF_SIZE;
      buf = malloc(size);

      if (buf)
        fp->_flags |= __SMBF;
    }

    if (buf) {
      fp->_bf._base = (unsigned char*)buf;
      fp->_bf._size = size > (size_t)INT_MAX ? INT_MAX : (int)size;
      if (mode == _IOLBF)
        fp->_flags |= __SLBF;
    } else {
      fp->_flags |= __SNBF; /* no memory: unbuffered */
      fp->_bf._base = fp->_nbuf;
      fp->_bf._size = 1;
      ret = EOF;
    }
  }

  fp->_p = fp->_bf._base;
  fp->_r = 0;
  set_w(fp);
  funlockfile(fp);
  return ret;
}

void setbuf(FILE* fp, char* buf) {
  setvbuf(fp, buf, buf ? _IOFBF : _IONBF, BUFSIZ);
}

void setbuffer(FILE* fp, char* buf, int size) {
  setvbuf(fp, buf, buf ? _IOFBF : _IONBF, (size_t)size);
}

int setlinebuf(FILE* fp) {
  return setvbuf(fp, NULL, _IOLBF, 0);
}

/* ---- opening and closing ---- */

FILE* fopen(const char* path, const char* mode) {
  int o, s, fd;
  FILE* fp;

  if (mrun_stdio_mode(mode, &o, &s))
    return NULL;
  fd = open(path, o, 0666);

  if (fd < 0)
    return NULL;
  fp = mrun_stdio_new(fd, s, o);

  if (!fp) {
    int err = errno;

    close(fd);
    errno = err ? err : ENOMEM;
    return NULL;
  }

  if (o & O_APPEND)
    fseeko(fp, 0, SEEK_END);
  return fp;
}

FILE* fdopen(int fd, const char* mode) {
  int o, s, access;
  FILE* fp;

  if (mrun_stdio_mode(mode, &o, &s))
    return NULL;

  if ((access = fcntl(fd, F_GETFL)) < 0)
    return NULL;
  access &= O_ACCMODE;

  if (access != O_RDWR && access != (o & O_ACCMODE)) {
    errno = EINVAL;
    return NULL;
  }

  fp = mrun_stdio_new(fd, s, o);

  if (!fp)
    return NULL;

  if (o & O_APPEND) {
    MRUN_FX(fp)->append = 1; /* fcntl cannot tell whether the descriptor has O_APPEND */
    fseeko(fp, 0, SEEK_END);
  }

  return fp;
}

static void reset_wide(FILE* fp) {
  struct mrun_fx* x = MRUN_FX(fp);

  free(x->wline);
  x->wline = NULL;
  x->wline_size = 0;
  x->orient = 0;
  memset(x->mbs, 0, sizeof x->mbs);
}

/* Release the buffers of a stream; its lock is held. */
static int release(FILE* fp) {
  int r = 0;

  if (fp->_flags & __SWR)
    r = sflush(fp);

  if (fp->_close && fp->_close(fp->_cookie) < 0)
    r = EOF;

  freebuf(fp);
  FREEUB(fp);
  free(fp->_lb._base);
  fp->_lb._base = NULL;
  reset_wide(fp);
  fp->_flags = 0;
  fp->_file = -1;
  return r;
}

int fclose(FILE* fp) {
  struct mrun_fx* x;
  int r;

  if (!fp || !fp->_flags) {
    errno = EBADF;
    return EOF;
  }

  x = MRUN_FX(fp);
  flockfile(fp);
  r = release(fp);
  funlockfile(fp);

  if (!x->is_std)
    mrun_stdio_discard(fp);

  return r;
}

FILE* freopen(const char* path, const char* mode, FILE* fp) {
  int o, s, fd, oldfd, keep;
  struct mrun_fx* x = MRUN_FX(fp);

  if (mrun_stdio_mode(mode, &o, &s)) {
    fclose(fp);
    return NULL;
  }

  flockfile(fp);
  keep = fp->_flags & __SNBF; /* stderr stays unbuffered */
  oldfd = fp->_close == fd_close ? fp->_file : -1;

  if (fp->_flags & __SWR)
    sflush(fp);

  if (!path) { /* only the mode changes; the descriptor stays */
    if (oldfd < 0) {
      funlockfile(fp);
      errno = EBADF;
      return NULL;
    }

    freebuf(fp);
    FREEUB(fp);
    reset_wide(fp);
    fp->_flags = (short)(s | keep);
    fp->_flags &= ~(__SEOF | __SERR);
    funlockfile(fp);
    return fp;
  }

  fd = open(path, o, 0666);

  if (fd < 0) {
    int err = errno;

    release(fp);
    funlockfile(fp);

    if (!x->is_std)
      mrun_stdio_discard(fp);

    errno = err;
    return NULL;
  }

  if (oldfd >= 0 && oldfd != fd) {
    /* The stream keeps its descriptor number: stdout stays 1. */
    if (dup2(fd, oldfd) >= 0) {
      close(fd);
      fd = oldfd;
    } else {
      close(oldfd);
    }
  } else if (oldfd < 0 && fp->_close) {
    fp->_close(fp->_cookie);
  }

  freebuf(fp);
  FREEUB(fp);
  free(fp->_lb._base);
  fp->_lb._base = NULL;
  reset_wide(fp);
  fp->_file = (short)fd;
  fp->_flags = (short)(s | keep);
  fp->_cookie = fp;
  fp->_read = fd_read;
  fp->_write = fd_write;
  fp->_seek = fd_seek;
  fp->_close = fd_close;
  x->append = 0;
  x->pid = 0;

  if (o & O_APPEND)
    fseeko(fp, 0, SEEK_END);
  funlockfile(fp);
  return fp;
}

FILE* fopen_extsn(const char* path, const char* mode) __asm("_fopen$DARWIN_EXTSN");

FILE* fopen_extsn(const char* path, const char* mode) {
  return fopen(path, mode);
}

int mrun_stdio_popen_fds(int* fds, int max) {
  struct mrun_fx* x;
  int n = 0;

  mrun_lock(&list_lock);
  for (x = list; x && n < max; x = x->next) {
    if (x->pid && x->fp->_flags)
      fds[n++] = x->fp->_file;
  }
  mrun_unlock(&list_lock);
  return n;
}

/* A file or an empty directory. The system call unlink of the loader fails without an errno value, so the
   directory is told apart by looking at it first. */
int remove(const char* path) {
  struct stat st;

  if (lstat(path, &st))
    return -1;
  if (S_ISDIR(st.st_mode))
    return rmdir(path);
  return unlink(path);
}
