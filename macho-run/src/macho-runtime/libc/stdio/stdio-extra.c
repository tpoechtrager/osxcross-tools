/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The less common parts of stdio on top of libc/stdio/stdio.c: lines, temporary files, pipes to a command, and
   streams on memory or on functions of the program. */
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include "mrunstdio.h"

size_t strnlen(const char*, size_t);
extern char** environ;
/* The SDKs of watchOS and tvOS mark the spawn functions unavailable (libc/process/process.c has them). */
extern int posix_spawn_file_actions_init(void**);
extern int posix_spawn_file_actions_destroy(void**);
extern int posix_spawn_file_actions_adddup2(void**, int, int);
extern int posix_spawn_file_actions_addclose(void**, int);
extern int posix_spawn(int*, const char*, void* const*, void* const*, char* const[], char* const[]);
int vasprintf(char**, const char*, va_list);

/* ---- lines ---- */

ssize_t getdelim(char** lineptr, size_t* n, int delim, FILE* fp) {
  size_t len = 0;
  int err = 0;

  if (!lineptr || !n) {
    errno = EINVAL;
    return -1;
  }

  if (!*lineptr || !*n) {
    char* p = realloc(*lineptr, 128);

    if (!p) {
      errno = ENOMEM;
      return -1;
    }

    *lineptr = p;
    *n = 128;
  }

  flockfile(fp);

  for (;;) {
    unsigned char* nl;
    size_t chunk;

    if (fp->_r <= 0 && __srefill(fp)) {
      err = (fp->_flags & __SERR) != 0;
      break;
    }

    nl = memchr(fp->_p, delim, (size_t)fp->_r);
    chunk = nl ? (size_t)(nl - fp->_p) + 1 : (size_t)fp->_r;

    if (len + chunk + 1 > *n) {
      size_t cap = *n * 2;
      char* p;

      if (cap < len + chunk + 1)
        cap = len + chunk + 1;
      p = realloc(*lineptr, cap);

      if (!p) {
        funlockfile(fp);
        errno = ENOMEM;
        return -1;
      }

      *lineptr = p;
      *n = cap;
    }

    memcpy(*lineptr + len, fp->_p, chunk);
    fp->_p += chunk;
    fp->_r -= (int)chunk;
    len += chunk;

    if (nl)
      break;
  }

  funlockfile(fp);

  if (err || !len)
    return -1;
  (*lineptr)[len] = 0;
  return (ssize_t)len;
}

ssize_t getline(char** lineptr, size_t* n, FILE* fp) {
  return getdelim(lineptr, n, '\n', fp);
}

/* The line stays valid until the next call on the stream; FILE._lb holds it. */
char* fgetln(FILE* fp, size_t* len) {
  char* buf;
  size_t n;
  ssize_t r;

  flockfile(fp);
  buf = (char*)fp->_lb._base;
  n = (size_t)fp->_lb._size;
  r = getdelim(&buf, &n, '\n', fp);
  fp->_lb._base = (unsigned char*)buf;
  fp->_lb._size = (int)n;
  funlockfile(fp);
  *len = r < 0 ? 0 : (size_t)r;
  return r < 0 ? NULL : buf;
}

/* ---- writing to a descriptor ---- */

int vdprintf(int fd, const char* fmt, va_list ap) {
  char* s;
  int n = vasprintf(&s, fmt, ap), off = 0;

  if (n < 0)
    return -1;

  while (off < n) {
    ssize_t w = write(fd, s + off, (size_t)(n - off));

    if (w <= 0) {
      if (w < 0 && errno == EINTR)
        continue;
      n = -1;
      break;
    }

    off += (int)w;
  }

  free(s);
  return n;
}

int dprintf(int fd, const char* fmt, ...) {
  va_list ap;
  int r;

  va_start(ap, fmt);
  r = vdprintf(fd, fmt, ap);
  va_end(ap);
  return r;
}

/* ---- temporary files ---- */

FILE* tmpfile(void) {
  char path[1024];
  const char* dir = getenv("TMPDIR");
  size_t n;
  int fd;
  FILE* fp;

  if (!dir || !*dir)
    dir = "/tmp";
  n = strlen(dir);

  if (n > sizeof path - 16) {
    errno = ENAMETOOLONG;
    return NULL;
  }

  memcpy(path, dir, n);
  strcpy(path + n - (n && dir[n - 1] == '/'), "/tmp.XXXXXX");
  fd = mkstemp(path);

  if (fd < 0)
    return NULL;
  unlink(path);
  fp = mrun_stdio_new(fd, __SRW, O_RDWR);

  if (!fp) {
    close(fd);
    errno = ENOMEM;
  }

  return fp;
}

/* ---- a command ---- */

FILE* popen(const char* cmd, const char* type) {
  int fds[2], reading, both, parent, child, target, others[64], n, i, err;
  void* fa = NULL;
  char* argv[4];
  int pid;
  FILE* fp;

  if (!type || (type[0] != 'r' && type[0] != 'w') || type[1 + strspn(type + 1, "+e")]) {
    errno = EINVAL;
    return NULL;
  }

  reading = type[0] == 'r';

  both = strchr(type, '+') != NULL; /* reads the output of the command and writes its input */

  if (both ? socketpair(AF_UNIX, SOCK_STREAM, 0, fds) < 0 : pipe(fds) < 0)
    return NULL;
  parent = reading ? fds[0] : fds[1];
  child = reading ? fds[1] : fds[0];
  target = reading ? 1 : 0;
  fp = mrun_stdio_new(parent, both ? __SRW : reading ? __SRD : __SWR, 0);

  if (!fp) {
    close(fds[0]);
    close(fds[1]);
    errno = ENOMEM;
    return NULL;
  }

  posix_spawn_file_actions_init(&fa);

  if (both)
    posix_spawn_file_actions_adddup2(&fa, child, !target);

  if (child != target) {
    posix_spawn_file_actions_adddup2(&fa, child, target);
    if (!both || child != !target)
      posix_spawn_file_actions_addclose(&fa, child);
  }

  if (!both || parent > 1) /* else the socket of the child has replaced it */
    posix_spawn_file_actions_addclose(&fa, parent);
  /* The command does not inherit the pipes of the earlier popen calls. */
  n = mrun_stdio_popen_fds(others, 63);

  for (i = 0; i < n; i++)
    posix_spawn_file_actions_addclose(&fa, others[i]);
  argv[0] = "sh";
  argv[1] = "-c";
  argv[2] = (char*)cmd;
  argv[3] = NULL;
  err = posix_spawn(&pid, "/bin/sh", &fa, NULL, argv, environ);
  posix_spawn_file_actions_destroy(&fa);
  close(child);

  if (err) {
    close(parent);
    mrun_stdio_discard(fp);
    errno = err;
    return NULL;
  }

  MRUN_FX(fp)->pid = pid;
  return fp;
}

int pclose(FILE* fp) {
  int pid = MRUN_FX(fp)->pid, status;

  if (!pid) {
    errno = ECHILD;
    return -1;
  }

  fclose(fp);

  while (waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR)
      return -1;
  }

  return status;
}

/* ---- memory ---- */

struct mem {
  char* buf;
  size_t size, pos, max; /* max: the end of the data (fmemopen: the first NUL, or what was written) */
  int own, append, bin;
};

static int mem_read(void* c, char* b, int n) {
  struct mem* m = c;

  if (m->pos >= m->max)
    return 0;
  if ((size_t)n > m->max - m->pos)
    n = (int)(m->max - m->pos);
  memcpy(b, m->buf + m->pos, (size_t)n);
  m->pos += (size_t)n;
  return n;
}

static int mem_write(void* c, const char* b, int n) {
  struct mem* m = c;

  if (m->append)
    m->pos = m->max;

  if (m->pos >= m->size) /* errno stays as it is, as on Darwin */
    return -1;

  if ((size_t)n > m->size - m->pos)
    n = (int)(m->size - m->pos);

  if (m->pos > m->max)
    memset(m->buf + m->max, 0, m->pos - m->max);
  memcpy(m->buf + m->pos, b, (size_t)n);
  m->pos += (size_t)n;

  if (m->pos > m->max)
    m->max = m->pos;

  /* Darwin ends the data at the position after every write (also over data that follows, also for "r+"), except
     with "b" in the mode. */
  if (!m->bin && m->pos < m->size)
    m->buf[m->pos] = 0;
  return n;
}

static fpos_t mem_seek(void* c, fpos_t off, int whence) {
  struct mem* m = c;
  fpos_t base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? (fpos_t)m->pos : (fpos_t)m->max;

  if (base + off < 0 || (uint64_t)(base + off) > m->size) {
    errno = EINVAL;
    return -1;
  }

  m->pos = (size_t)(base + off);
  return base + off;
}

static int mem_close(void* c) {
  struct mem* m = c;

  if (m->own)
    free(m->buf);
  free(m);
  return 0;
}

FILE* fmemopen(void* buf, size_t size, const char* mode) {
  int o, s, plus;
  struct mem* m;
  FILE* fp;

  if (mrun_stdio_mode(mode, &o, &s))
    return NULL;
  plus = s == __SRW;

  if (!size || (!buf && !plus)) {
    errno = EINVAL;
    return NULL;
  }

  m = calloc(1, sizeof *m);

  if (!m) {
    errno = ENOMEM;
    return NULL;
  }

  m->size = size;
  m->buf = buf;
  m->bin = strchr(mode, 'b') != NULL;

  if (!buf) {
    m->buf = calloc(1, size);
    m->own = 1;
  }

  fp = m->buf ? mrun_stdio_alloc() : NULL;

  if (!fp) {
    if (m->own)
      free(m->buf);
    free(m);
    errno = ENOMEM;
    return NULL;
  }

  if (mode[0] == 'r') {
    m->max = size;
  } else if (mode[0] == 'w') {
    m->buf[0] = 0;
  } else {
    m->max = strnlen(m->buf, size);
    m->pos = m->max;
    m->append = 1;
  }

  fp->_flags = (short)s;
  fp->_cookie = m;
  fp->_read = s & (__SRD | __SRW) ? mem_read : NULL;
  fp->_write = s & (__SWR | __SRW) ? mem_write : NULL;
  fp->_seek = mem_seek;
  fp->_close = mem_close;
  setvbuf(fp, NULL, _IONBF, 0); /* as on Darwin: a write past the end fails at once and the data is in the buffer */
  return fp;
}

struct mstream {
  char** bufp;
  size_t* sizep;
  char* buf;
  size_t len, pos, cap;
};

static void ms_publish(struct mstream* m) {
  *m->bufp = m->buf;
  *m->sizep = m->pos < m->len ? m->pos : m->len;
}

static int ms_write(void* c, const char* b, int n) {
  struct mstream* m = c;
  size_t need = m->pos + (size_t)n + 1;

  if (need > m->cap) {
    size_t cap = m->cap * 2 > need ? m->cap * 2 : need;
    char* p = realloc(m->buf, cap);

    if (!p) {
      errno = ENOMEM;
      return -1;
    }

    m->buf = p;
    m->cap = cap;
  }

  if (m->pos > m->len)
    memset(m->buf + m->len, 0, m->pos - m->len);
  memcpy(m->buf + m->pos, b, (size_t)n);
  m->pos += (size_t)n;

  if (m->pos > m->len)
    m->len = m->pos;
  m->buf[m->len] = 0;
  ms_publish(m);
  return n;
}

static fpos_t ms_seek(void* c, fpos_t off, int whence) {
  struct mstream* m = c;
  fpos_t base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? (fpos_t)m->pos : (fpos_t)m->len;

  if (base + off < 0) {
    errno = EINVAL;
    return -1;
  }

  m->pos = (size_t)(base + off);
  ms_publish(m);
  return base + off;
}

static int ms_close(void* c) {
  ms_publish(c);
  free(c);
  return 0;
}

FILE* open_memstream(char** bufp, size_t* sizep) {
  struct mstream* m;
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

  m->buf = calloc(1, 16);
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
  ms_publish(m);
  fp->_flags = __SWR;
  fp->_cookie = m;
  fp->_write = ms_write;
  fp->_seek = ms_seek;
  fp->_close = ms_close;
  return fp;
}

/* ---- functions of the program ---- */

FILE* funopen(const void* cookie, int (*readfn)(void*, char*, int), int (*writefn)(void*, const char*, int),
              fpos_t (*seekfn)(void*, fpos_t, int), int (*closefn)(void*)) {
  FILE* fp;

  if (!readfn && !writefn) {
    errno = EINVAL;
    return NULL;
  }

  fp = mrun_stdio_alloc();

  if (!fp) {
    errno = ENOMEM;
    return NULL;
  }

  fp->_flags = (short)(readfn ? (writefn ? __SRW : __SRD) : __SWR);
  fp->_cookie = (void*)cookie;
  fp->_read = readfn;
  fp->_write = writefn;
  fp->_seek = seekfn;
  fp->_close = closefn;
  return fp;
}

/* ---- other ---- */

char* ctermid(char* s) {
  static char buf[] = "/dev/tty";

  if (!s)
    return buf;
  strcpy(s, buf);
  return s;
}

/* The line of stdin without its newline; there is no limit on its length, as the standard says. */
char* gets(char* s) {
  char* d = s;
  int c;

  flockfile(stdin);
  while ((c = getc_unlocked(stdin)) != EOF && c != '\n')
    *d++ = (char)c;
  funlockfile(stdin);

  if (c == EOF && d == s)
    return NULL;
  *d = 0;
  return s;
}
