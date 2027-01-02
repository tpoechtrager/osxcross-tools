/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* C library functions that Xcode's clang and libc++ import beyond the ones the Clang built by us needs:
   standard I/O on files, time conversion, math, UUID and address text conversion, and stubs of
   services that the emulator does not have. They fail the way a system without the feature does. The errno
   values are those of Darwin. */
#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>

size_t strnlen(const char*, size_t); /* not declared by the iOS 4.2 SDK */
#ifndef O_CLOEXEC
#define O_CLOEXEC 0x01000000
#endif
#ifndef CLOCK_MONOTONIC /* the iOS 4.2 SDK has no clock_gettime; the C library has one */
#define CLOCK_MONOTONIC 6
extern int clock_gettime(int, struct timespec*);
#endif

extern int mrun_dup2(int, int);
extern unsigned char* CC_SHA256(const void* data, uint32_t len, unsigned char* md);

/* The tick of mach_absolute_time is that of mach_timebase_info: 24 MHz on arm64, as on Apple silicon (numer 125,
   denom 3), a nanosecond elsewhere. The other clocks count nanoseconds. */
struct mach_timebase_info_data {
  uint32_t numer, denom;
};

uint64_t mach_absolute_time(void) {
  struct timespec ts;
  uint64_t ns;

  clock_gettime(CLOCK_MONOTONIC, &ts);
  ns = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
#if defined(__aarch64__)
  return ns / 125 * 3 + ns % 125 * 3 / 125;
#else
  return ns;
#endif
}

/* Sleeps until mach_absolute_time() reaches DEADLINE; KERN_ABORTED if a signal ended the sleep. */
int mach_wait_until(uint64_t deadline) {
  uint64_t now = mach_absolute_time(), ns;
  struct timespec ts;

  if (deadline <= now)
    return 0;
  ns = deadline - now;
#if defined(__aarch64__)
  ns = ns / 3 * 125 + (ns % 3 * 125 + 2) / 3;
#endif
  ts.tv_sec = (time_t)(ns / 1000000000);
  ts.tv_nsec = (long)(ns % 1000000000);
  return nanosleep(&ts, 0) ? 14 : 0;
}

/* The clock does not stop while the host sleeps; neither does the monotonic clock of the emulator. */
uint64_t mach_continuous_time(void) {
  return mach_absolute_time();
}

uint64_t mach_approximate_time(void) {
  return mach_absolute_time();
}

uint64_t mach_continuous_approximate_time(void) {
  return mach_absolute_time();
}

int mach_timebase_info(struct mach_timebase_info_data* info) {
#if defined(__aarch64__)
  info->numer = 125;
  info->denom = 3;
#else
  info->numer = 1;
  info->denom = 1;
#endif
  return 0;
}



intmax_t imaxabs(intmax_t j) {
  return j < 0 ? -j : j;
}

/* ---- UUID, random bytes, host identity ---- */

void uuid_unparse(const unsigned char uu[16], char out[37]) {
  static const char hex[] = "0123456789ABCDEF";
  int o = 0;

  for (int i = 0; i < 16; i++) {
    if (i == 4 || i == 6 || i == 8 || i == 10)
      out[o++] = '-';
    out[o++] = hex[uu[i] >> 4];
    out[o++] = hex[uu[i] & 15];
  }

  out[o] = 0;
}

extern int mrun_entropy(void* buf, unsigned long n);

/* From the host, not from the generator of arc4random. */
int getentropy(void* buf, size_t len) {
  int r = len > 256 ? -EIO : mrun_entropy(buf, len);

  if (r == 0)
    return 0;
  errno = -r;
  return -1;
}

/* The UUID of this computer, made of the id that Linux and FreeBSD give an installation (or of the host name), which stays
   the same between runs. A UUID of version 5, as on macOS. */
int gethostuuid(unsigned char uu[16], const struct timespec* wait) {
  static const char* const files[] = {"/etc/machine-id", "/etc/hostid"};
  char id[256] = "macho-run host ";
  size_t used = strlen(id);
  ssize_t n = 0;
  unsigned char md[32];

  (void)wait;

  for (int i = 0; i < 2 && n <= 0; i++) {
    int saved = errno, fd = open(files[i], O_RDONLY | O_CLOEXEC);

    if (fd >= 0) {
      n = read(fd, id + used, sizeof id - used);
      close(fd);
    }

    errno = saved;
  }

  if (n <= 0) {
    if (gethostname(id + used, sizeof id - used - 1) < 0)
      return -1;
    n = (ssize_t)strlen(id + used);
  }

  CC_SHA256(id, (uint32_t)(used + (size_t)n), md);
  memcpy(uu, md, 16);
  uu[6] = (unsigned char)((uu[6] & 0x0f) | 0x50);
  uu[8] = (unsigned char)((uu[8] & 0x3f) | 0x80);
  return 0;
}

/* ---- services that do not exist ---- */

int clonefile(const char* from, const char* to, unsigned flags) {
  (void)from;
  (void)to;
  (void)flags;
  errno = ENOTSUP; /* the caller copies the data */
  return -1;
}

int fsctl(const char* path, unsigned long request, void* data, unsigned options) {
  (void)path;
  (void)request;
  (void)data;
  (void)options;
  errno = ENOTSUP;
  return -1;
}

/* The checked variant of FD_SET: every descriptor is valid here. */
int __darwin_check_fd_set_overflow(int fd, const void* set, int unlimited) {
  (void)fd;
  (void)set;
  (void)unlimited;
  return 1;
}

int kdebug_trace(unsigned code, unsigned long a, unsigned long b, unsigned long c, unsigned long d) {
  (void)code;
  (void)a;
  (void)b;
  (void)c;
  (void)d;
  errno = ENOTSUP;
  return -1;
}

uint64_t kdebug_trace_string(unsigned debugid, uint64_t str_id, const char* str) {
  (void)debugid;
  (void)str_id;
  (void)str;
  return 0;
}

/* ---- strings, files and time stamps, as programs that Clang compiles (SQLite, for one) use them ---- */
#include <sys/stat.h>
#include <sys/time.h>

/* The SDK turns these into the checked variants below. */
#undef strlcpy
#undef strlcat

size_t strlcpy(char* dst, const char* src, size_t size) {
  size_t len = strlen(src);

  if (size) {
    size_t n = len < size - 1 ? len : size - 1;

    memcpy(dst, src, n);
    dst[n] = 0;
  }

  return len;
}

size_t strlcat(char* dst, const char* src, size_t size) {
  size_t dlen = strnlen(dst, size);

  if (dlen == size)
    return size + strlen(src);
  return dlen + strlcpy(dst + dlen, src, size - dlen);
}

/* The checked variants of the SDK headers: the object size is not checked (as for __strcpy_chk). */
size_t __strlcpy_chk(char* dst, const char* src, size_t size, size_t os) {
  (void)os;
  return strlcpy(dst, src, size);
}

size_t __strlcat_chk(char* dst, const char* src, size_t size, size_t os) {
  (void)os;
  return strlcat(dst, src, size);
}

static void to_timespec(const struct timeval* tv, struct timespec* ts) {
  ts[0].tv_sec = tv[0].tv_sec;
  ts[0].tv_nsec = tv[0].tv_usec * 1000L;
  ts[1].tv_sec = tv[1].tv_sec;
  ts[1].tv_nsec = tv[1].tv_usec * 1000L;
}

extern int futimens(int, const struct timespec[2]);
extern int utimensat(int, const char*, const struct timespec[2], int);

int futimes(int fd, const struct timeval tv[2]) {
  struct timespec ts[2];

  if (!tv)
    return futimens(fd, 0);
  to_timespec(tv, ts);
  return futimens(fd, ts);
}

int utimes(const char* path, const struct timeval tv[2]) {
  struct timespec ts[2];

  if (!tv)
    return utimensat(-2 /* AT_FDCWD */, path, 0, 0);
  to_timespec(tv, ts);
  return utimensat(-2, path, ts, 0);
}

int lutimes(const char* path, const struct timeval tv[2]) {
  struct timespec ts[2];

  if (!tv)
    return utimensat(-2 /* AT_FDCWD */, path, 0, 0x0020 /* AT_SYMLINK_NOFOLLOW */);
  to_timespec(tv, ts);
  return utimensat(-2, path, ts, 0x0020);
}

void srandomdev(void) {
  srandom(arc4random());
}


/* ---- ids, login name and chroot, as for a process without privileges on macOS 26 ---- */

int setruid(uid_t u) {
  return setreuid(u, (uid_t)-1);
}

int setrgid(gid_t g) {
  return setregid(g, (gid_t)-1);
}

int getlogin_r(char* name, size_t size) {
  struct passwd* pw = getpwuid(getuid());

  if (!pw)
    return ENXIO;
  if (strlen(pw->pw_name) >= size)
    return ERANGE;
  strcpy(name, pw->pw_name);
  return 0;
}

char* getlogin(void) {
  static char name[256]; /* MAXLOGNAME is 255 */

  return getlogin_r(name, sizeof name) ? NULL : name;
}

/* The emulator cannot change the root directory, so the call fails also for root. */
int chroot(const char* path) {
  (void)path;
  errno = EPERM;
  return -1;
}

/* ---- syscall ---- */

#if defined(__aarch64__) || defined(__x86_64__)
typedef unsigned long long sysarg_t; /* a register, also with the 32-bit long of arm64_32 */
#else
typedef unsigned long sysarg_t;
#endif

long mrun_syscall6(const sysarg_t args[6], int number);

/* __syscall is the same with a 64-bit result, for calls that return an offset or a pointer. */
static long syscall_args(int number, va_list ap) {
  sysarg_t args[6];
  long r;

  for (int i = 0; i < 6; i++)
    args[i] = va_arg(ap, unsigned long);
  r = mrun_syscall6(args, number);
  if (r < 0 && r >= -4095) {
    errno = (int)-r;
    return -1;
  }
  return r;
}

int syscall(int number, ...) {
  va_list ap;
  long r;

  va_start(ap, number);
  r = syscall_args(number, ap);
  va_end(ap);
  return (int)r;
}

#ifdef __LP64__
long __syscall(long number, ...) {
  va_list ap;
  long r;

  va_start(ap, number);
  r = syscall_args((int)number, ap);
  va_end(ap);
  return r;
}
#endif

int nice(int increment) {
  errno = 0;

  int old = getpriority(PRIO_PROCESS, 0);

  if (old == -1 && errno)
    return -1;
  if (setpriority(PRIO_PROCESS, 0, old + increment)) {
    if (errno == EACCES)
      errno = EPERM;
    return -1;
  }
  return getpriority(PRIO_PROCESS, 0);
}

/* The BSD form without arguments returns the new process group. */
pid_t setpgrp(void) {
  return setpgid(0, 0) ? -1 : getpgrp();
}

int sethostname(const char* name, int length) {
  (void)name;
  (void)length;
  errno = EPERM;
  return -1;
}

int getgroups_extsn(int, gid_t*) __asm("_getgroups$DARWIN_EXTSN");
int getgroups_extsn(int n, gid_t* groups) {
  return getgroups(n, groups);
}

/* The streams here take any descriptor, which is what the extension of fdopen is about. */
FILE* fdopen_extsn(int, const char*) __asm("_fdopen$DARWIN_EXTSN");
FILE* fdopen_extsn(int fd, const char* mode) {
  return fdopen(fd, mode);
}

/* There is no dyld shared cache. */
int _dyld_shared_cache_contains_path(const char* path) {
  (void)path;
  return 0;
}
