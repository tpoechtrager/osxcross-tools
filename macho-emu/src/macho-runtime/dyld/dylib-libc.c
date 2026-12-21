/* What dylibs of GCC's runtime (libstdc++) import from libSystem and the C library of the emulator did not
   have. Small and honest: where the emulator cannot do a call, the function fails with ENOSYS. */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <setjmp.h>

#ifndef AT_FDCWD /* iOS SDKs before 8 do not have them */
#define AT_FDCWD -2
#define AT_REMOVEDIR 0x80
#endif

extern int emu_file_extra(int64_t*);

static int extra(int op, int fd, const void* buf, uint64_t count, int64_t offset) {
  int64_t req[] = {op, fd, (int64_t)(uintptr_t)buf, (int64_t)count, offset, 0};
  int e = emu_file_extra(req);

  if (e) {
    errno = e;
    return -1;
  }

  return 0;
}

int chmod(const char* path, mode_t mode) {
  return extra(4, 0, path, 0, mode);
}

int fchmod(int fd, mode_t mode) {
  return extra(5, fd, 0, 0, mode);
}

int truncate(const char* path, off_t length) {
  return extra(6, 0, path, 0, length);
}

long pathconf(const char* path, int name) {
  (void)path;

  switch (name) {
    case 1:
      return 32767; /* _PC_LINK_MAX */
    case 4:
      return 255; /* _PC_NAME_MAX */
    case 5:
      return 1024; /* _PC_PATH_MAX */
    case 6:
      return 512; /* _PC_PIPE_BUF */
    case 7:
      return 1; /* _PC_CHOWN_RESTRICTED */
    case 8:
      return 1; /* _PC_NO_TRUNC */
  }

  errno = EINVAL;
  return -1;
}

/* frexp: x = m * 2^e with 0.5 <= |m| < 1. long double is double on these targets. */
double frexp(double x, int* e) {
  union {
    double d;
    uint64_t u;
  } v = {x};

  int ex = (int)((v.u >> 52) & 0x7ff);
  *e = 0;
  if (ex == 0x7ff || x == 0)
    return x;
  if (ex == 0) {
    v.d = x * 18014398509481984.0; /* 2^54 */
    ex = (int)((v.u >> 52) & 0x7ff) - 54;
  }
  *e = ex - 1022;
  v.u = (v.u & ~(0x7ffULL << 52)) | (1022ULL << 52);
  return v.d;
}

float frexpf(float x, int* e) {
  union {
    float f;
    uint32_t u;
  } v = {x};

  int ex = (int)((v.u >> 23) & 0xff);
  *e = 0;
  if (ex == 0xff || x == 0)
    return x;
  if (ex == 0) {
    v.f = x * 16777216.0f; /* 2^24 */
    ex = (int)((v.u >> 23) & 0xff) - 24;
  }
  *e = ex - 126;
  v.u = (v.u & ~(0xffu << 23)) | (126u << 23);
  return v.f;
}

long double frexpl(long double x, int* e) {
  return frexp((double)x, e);
}

/* One thread: nothing to wait for. */

struct emu_utimbuf {
  long actime, modtime;
};

int utime(const char* path, const struct emu_utimbuf* t) {
  return extra(7, 0, path, t ? (int64_t)t->actime * 1000000000 : -1,
               t ? (int64_t)t->modtime * 1000000000 : -1);
}

#if defined(__arm__) && __ARM_ARCH >= 7
/* The 8-byte atomic load of libgcc (armv6 has it in atomic8-armv6.c). A plain ldrd is not atomic on every ARMv7
   CPU, ldrexd is; Clang expands the builtin in place. */
unsigned long long __atomic_load_8(const volatile void* p, int order) {
  typedef unsigned long long __attribute__((aligned(8))) u64a; /* the type of Darwin ARM has 4 byte alignment */

  return __atomic_load_n((const volatile u64a*)p, order);
}
#endif

/* Threads: macho-runtime/libc/pthread-stubs.c. */
uid_t getuid(void);

uid_t geteuid(void) {
  return 501;
}

gid_t getgid(void) {
  return 20;
}

gid_t getegid(void) {
  return 20;
}

int getloadavg(double* l, int n) {
  (void)l;
  (void)n;
  return -1;
}

int strncasecmp(const char* a, const char* b, size_t n) {
  for (; n; n--, a++, b++) {
    int x = *a, y = *b;

    if (x >= 'A' && x <= 'Z')
      x += 32;
    if (y >= 'A' && y <= 'Z')
      y += 32;
    if (x != y)
      return x - y;
    if (!x)
      break;
  }

  return 0;
}

extern char** environ;

char*** _NSGetEnviron(void) {
  return &environ;
}

int mprotect(void* a, size_t n, int prot) {
  (void)a;
  (void)n;
  (void)prot;
  return 0;
} /* no-op: protections are not enforced */
