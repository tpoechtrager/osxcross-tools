/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// The loader supplies fixed-width values. Use the target headers for struct stat.
#include <sys/stat.h>
#include <sys/mman.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/syslimits.h>

extern int mrun_info(uintptr_t, void*, unsigned);
extern long mrun_mmap(const int64_t*);
extern long mrun_munmap(void*, size_t);
extern long mrun_madvise(void*, size_t, int);
extern long mrun_mprotect(void*, size_t, int);
extern long mrun_msync(void*, size_t, int);
extern long mrun_mincore(const void*, size_t, char*);
extern long mrun_mlock(const void*, size_t);
extern long mrun_munlock(const void*, size_t);
extern long mrun_minherit(void*, size_t, int);

static int check(int e) {
  if (!e)
    return 0;
  errno = e;
  return -1;
}

/* The loader returns 20 words: dev, ino, mode, nlink, uid, gid, rdev, size, atime, mtime, ctime and birthtime
   (seconds, nanoseconds), blksize, blocks, flags, gen. */
static int fill(int e, const int64_t* v, struct stat* s) {
  if (check(e))
    return -1;
  memset(s, 0, sizeof *s);
  s->st_dev = v[0];
  s->st_ino = v[1];
  s->st_mode = v[2];
  s->st_nlink = v[3];
  s->st_uid = v[4];
  s->st_gid = v[5];
  s->st_rdev = v[6];
  s->st_size = v[7];
  s->st_atimespec.tv_sec = v[8];
  s->st_atimespec.tv_nsec = v[9];
  s->st_mtimespec.tv_sec = v[10];
  s->st_mtimespec.tv_nsec = v[11];
  s->st_ctimespec.tv_sec = v[12];
  s->st_ctimespec.tv_nsec = v[13];
#if __DARWIN_64_BIT_INO_T
  s->st_birthtimespec.tv_sec = v[14];
  s->st_birthtimespec.tv_nsec = v[15];
#endif
  s->st_blksize = v[16];
  s->st_blocks = v[17];
  s->st_flags = v[18];
  s->st_gen = v[19];
  return 0;
}

static int info(uintptr_t key, struct stat* s, unsigned op) {
  int64_t v[20];

  return fill(mrun_info(key, v, op), v, s);
}

int stat(const char* p, struct stat* s) {
  return info((uintptr_t)p, s, 0);
}

int lstat(const char* p, struct stat* s) {
  return info((uintptr_t)p, s, 1);
}

int fstat(int fd, struct stat* s) {
  return info(fd, s, 2);
}

/* The iPhoneOS 4.2 SDK (armv6) predates the *at functions; values from later SDKs. */
#include <fcntl.h>
#ifndef AT_FDCWD
#define AT_FDCWD -2
#endif
#ifndef AT_SYMLINK_NOFOLLOW
#define AT_SYMLINK_NOFOLLOW 0x0020
#endif
int fstatat(int fd, const char* p, struct stat* s, int flag) {
  int64_t req[3] = {fd, (int64_t)(uintptr_t)p, flag};
  int64_t v[20];

  return fill(mrun_info((uintptr_t)req, v, 32), v, s);
}

static char* path(const char* p, char* out, size_t size) {
  char buf[PATH_MAX];

  if (check(mrun_info((uintptr_t)p, buf, p ? 4 : 5)))
    return NULL;
  size_t need = strlen(buf) + 1;

  if (!out && !size)
    size = need;
  if (size < need) {
    errno = ERANGE;
    return NULL;
  }

  if (!out)
    out = malloc(size);
  return out ? memcpy(out, buf, need) : NULL;
}

/* realpath failed for P. As realpath(3) of Darwin says, OUT gets the path that caused the error: the resolved path of
   what exists and the first name that does not, for a link the one that it names. */
static void unresolved(const char* p, char* out, int depth) {
  char prefix[PATH_MAX], good[PATH_MAX], link[PATH_MAX];
  size_t n = 0, len;
  ssize_t target;

  if (strlen(p) >= sizeof prefix)
    return;

  if (*p == '/')
    strcpy(good, "/");
  else if (mrun_info(0, good, 5))
    return;

  for (;;) {
    size_t start;

    while (p[n] == '/')
      n++;
    start = n;
    while (p[n] && p[n] != '/')
      n++;
    if (n == start)
      return;

    memcpy(prefix, p, n);
    prefix[n] = 0;

    if (!mrun_info((uintptr_t)prefix, link, 4)) {
      strcpy(good, link);
      continue;
    }

    len = strlen(good);
    if (len + 1 + (n - start) >= PATH_MAX)
      return;
    if (len > 1)
      good[len++] = '/';
    memcpy(good + len, p + start, n - start);
    good[len + n - start] = 0;
    target = readlink(good, link, sizeof link - 1);

    if (target > 0 && depth < 32) {
      link[target] = 0;

      if (*link == '/') {
        unresolved(link, out, depth + 1);
        return;
      }

      if (len + (size_t)target < PATH_MAX) {
        strcpy(good + len, link);
        unresolved(good, out, depth + 1);
        return;
      }
    }

    strcpy(out, good);
    return;
  }
}

char* realpath(const char* p, char* out) {
  char buf[PATH_MAX];
  char* r;
  size_t n;

  if (!p) {
    errno = EINVAL;
    return NULL;
  }

  /* Darwin does not mind a slash behind a file. */
  n = strlen(p);

  if (n > 1 && n < sizeof buf && p[n - 1] == '/') {
    memcpy(buf, p, n + 1);
    while (n > 1 && buf[n - 1] == '/')
      buf[--n] = 0;
    p = buf;
  }

  r = path(p, out, PATH_MAX);

  if (!r && out && *p) {
    int e = errno;

    unresolved(p, out, 0);
    errno = e;
  }

  return r;
}

char* getcwd(char* out, size_t size) {
  if (out && !size) {
    errno = EINVAL;
    return NULL;
  }

  return path(NULL, out, size);
}

/* The loader returns -errno for an error. */
static int merr(long r) {
  if (r >= 0)
    return 0;
  errno = (int)-r;
  return -1;
}

void* mmap(void* addr, size_t len, int prot, int flags, int fd, off_t offset) {
  int64_t b[6] = {(int64_t)(uintptr_t)addr, (int64_t)len, prot, flags, fd, offset};
  long r = mrun_mmap(b);

  if (r < 0 && r > -4096) {
    errno = (int)-r;
    return MAP_FAILED;
  }

  return (void*)r;
}

int munmap(void* p, size_t n) {
  return merr(mrun_munmap(p, n));
}

/* As on macOS, the pages keep their contents, also with MADV_DONTNEED, MADV_FREE and MADV_FREE_REUSABLE; MADV_ZERO
   zeroes them (see the loader's Madvise). */
int madvise(void* p, size_t n, int advice) {
  return merr(mrun_madvise(p, n, advice));
}

int mprotect(void* p, size_t n, int prot) {
  return merr(mrun_mprotect(p, n, prot));
}

int msync(void* p, size_t n, int flags) {
  return merr(mrun_msync(p, n, flags));
}

int mlock(const void* p, size_t n) {
  return merr(mrun_mlock(p, n));
}

int munlock(const void* p, size_t n) {
  return merr(mrun_munlock(p, n));
}

/* One byte per page, as Darwin: 0x80 for a page that is not resident or not mapped (no error there), 0x87
   (resident, referenced, modified) for a resident page of anonymous memory, 0x03 for one of a file. The loader cannot
   tell a page that was only read from one that was written. */
int mincore(const void* p, size_t n, char* vec) {
  return merr(mrun_mincore(p, n, vec));
}

int minherit(void* p, size_t n, int inherit) {
  return merr(mrun_minherit(p, n, inherit));
}

#include <stdarg.h>
#include <fcntl.h>
#include <mrunnet.h>
extern int mrun_open(const char*, int, int);

int open(const char* path, int flags, ...) {
  int mode = 0;

  if (flags & O_CREAT) {
    va_list ap;
    va_start(ap, flags);
    mode = va_arg(ap, int);
    va_end(ap);
  }

  int fd;
  /* -MRUN_NET_RETRY: a handler with SA_RESTART interrupted the wait for the lock of O_SHLOCK or O_EXLOCK. */
  do {
    fd = mrun_open(path, flags, mode);
  } while (fd == -MRUN_NET_RETRY);
  if (fd >= 0)
    return fd;
  errno = -fd;
  return -1;
}
