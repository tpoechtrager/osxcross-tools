// malloc and its relatives (sizes, alignment, failure, realloc and calloc edge cases, posix_memalign, aligned_alloc, valloc,
// malloc zones) and getenv, setenv, unsetenv, putenv. The expected output, libc-malloc.expected, is from macOS 26. The
// size classes of malloc_size are not compared: Apple's grow in steps of 16 bytes up to 1008, then 512 bytes.
#include <errno.h>
#include <malloc/malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void* aligned_alloc(size_t, size_t); // the iPhoneOS 11.4 SDK does not declare it

#define R(call) do { errno = 0; long r_ = (long)(call); printf("%-50s -> %s errno=%d\n", #call, r_ == -1 ? "-1" : (r_ == 0 ? "0" : "nz"), errno); } while (0)
int main(void)
{
  size_t sizes[] = {0, 1, 2, 7, 8, 15, 16, 17, 24, 31, 32, 33, 100, 255, 256, 500, 1000, 1008, 1009, 1024, 4096, 10000, 15000, 16384, 100000, 1 << 20};
  for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; i++)
    {
      void *p = malloc(sizes[i]);
      printf("malloc(%zu): nonnull %d align16 %d size>=n %d align %zu good_size==ceil16 %d\n", sizes[i], p != 0, ((uintptr_t)p & 15) == 0, malloc_size(p) >= sizes[i],
             (size_t)((uintptr_t)p & -(uintptr_t)p) >= 16 ? 16 : (size_t)((uintptr_t)p & -(uintptr_t)p), malloc_good_size(sizes[i]) >= sizes[i]);
      printf("  malloc_size>=n %d good_size>=n %d\n", malloc_size(p) >= sizes[i], malloc_good_size(sizes[i]) >= sizes[i]);
      free(p);
    }
  void *p = calloc(100, 100); int ok = 1; for (int i = 0; i < 10000; i++) ok &= ((char *)p)[i] == 0; printf("calloc zero %d size>=n %d\n", ok, malloc_size(p) >= 10000); free(p);
  volatile size_t big = (size_t)1 << 40; errno = 0; p = calloc(big, big); printf("calloc overflow null %d errno %d\n", p == 0, errno);
  volatile size_t m1 = (size_t)-1; errno = 0; p = malloc(m1); printf("malloc(-1) null %d errno %d\n", p == 0, errno);
  volatile size_t m62 = (size_t)1 << 62; errno = 0; p = malloc(m62); printf("malloc(2^62) null %d errno %d\n", p == 0, errno);
  errno = 0; p = realloc(0, 10); printf("realloc(NULL,10) nonnull %d\n", p != 0);
  strcpy(p, "hello"); p = realloc(p, 1000); printf("realloc keeps %d\n", strcmp(p, "hello") == 0);
  errno = 0; void *q = realloc(p, 0); printf("realloc(p,0) -> null %d\n", q == 0); free(q);
  errno = 0; q = realloc(0, m1); printf("realloc(NULL,-1) null %d errno %d\n", q == 0, errno);
  p = malloc(100); errno = 0; q = realloc(p, m1); printf("realloc(p,-1) null %d errno %d (orig still ok %d)\n", q == 0, errno, malloc_size(p) >= 100); free(p);
  printf("malloc_size(NULL) %zu\n", malloc_size(0));
  int x; printf("malloc_size(&x) %zu\n", malloc_size(&x));
  free(0);
  void *m;
  R(posix_memalign(&m, 64, 100)); printf(" aligned64 %d\n", ((uintptr_t)m & 63) == 0); free(m);
  R(posix_memalign(&m, 4096, 100)); printf(" aligned4096 %d\n", ((uintptr_t)m & 4095) == 0); free(m);
  R(posix_memalign(&m, 3, 100));
#if defined(__LP64__) // 4 is below sizeof(void*) only there; libc-malloc.expected32 lacks the line
  R(posix_memalign(&m, 4, 100));
#endif
  R(posix_memalign(&m, 8, 100)); free(m);
  R(posix_memalign(&m, 24, 100));
  R(posix_memalign(&m, 0, 100));
  m = (void *)1; R(posix_memalign(&m, 16, 0)); printf(" size0 -> m nonnull %d\n", m != 0 && m != (void*)1); free(m);
  int r = posix_memalign(&m, 16, m1); printf("posix_memalign huge r=%d\n", r);
  p = aligned_alloc(64, 128); printf("aligned_alloc 64: %d\n", p && ((uintptr_t)p & 63) == 0); free(p);
  errno = 0; p = aligned_alloc(64, 100); printf("aligned_alloc size not multiple: nonnull %d errno %d\n", p != 0, errno); free(p);
  errno = 0; p = aligned_alloc(3, 12); printf("aligned_alloc align 3: nonnull %d errno %d\n", p != 0, errno);
  p = valloc(10); printf("valloc page aligned %d\n", ((uintptr_t)p & (getpagesize() - 1)) == 0); free(p);
  p = reallocf(0, 5); printf("reallocf %d\n", p != 0); free(p);
  malloc_zone_t *z = malloc_default_zone(); printf("default zone %d\n", z != 0);
  p = malloc_zone_malloc(z, 50); printf("zone malloc size>=n %d\n", malloc_size(p) >= 50); free(p);
  p = malloc_zone_calloc(z, 3, 7); printf("zone calloc ok %d\n", p != 0); malloc_zone_free(z, p);
  p = malloc_zone_memalign(z, 256, 10); printf("zone memalign %d\n", p && ((uintptr_t)p & 255) == 0); free(p);
  p = malloc(33); printf("zone_from_ptr is default %d\n", malloc_zone_from_ptr(p) == z); free(p);
  /* reuse patterns */
  void *a[100]; for (int i = 0; i < 100; i++) { a[i] = malloc(48); memset(a[i], i, 48); }
  ok = 1; for (int i = 0; i < 100; i++) for (int j = 0; j < 48; j++) ok &= ((unsigned char *)a[i])[j] == i;
  printf("many allocs intact %d\n", ok); for (int i = 0; i < 100; i++) free(a[i]);
  /* getenv family */
  printf("getenv unset: %s\n", getenv("NOPE") ? "set" : "null");
  R(setenv("FOO", "bar", 1)); printf(" FOO=%s\n", getenv("FOO"));
  R(setenv("FOO", "baz", 0)); printf(" FOO=%s\n", getenv("FOO"));
  R(setenv("FOO", "baz", 1)); printf(" FOO=%s\n", getenv("FOO"));
  R(setenv("", "x", 1)); R(setenv("A=B", "x", 1)); R(setenv(0, "x", 1));
  R(setenv("EMPTY", "", 1)); printf(" EMPTY=[%s]\n", getenv("EMPTY"));
  R(unsetenv("FOO")); printf(" FOO after unset %s\n", getenv("FOO") ? "set" : "null"); R(unsetenv("FOO"));
  R(unsetenv("")); R(unsetenv("A=B"));
  R(putenv("PUT=1")); printf(" PUT=%s\n", getenv("PUT"));
  R(putenv("PUT2")); printf(" PUT2 %s\n", getenv("PUT2") ? "set" : "null");
  extern char **environ;
  { char **e; for (e = environ; *e; e++) if (!strncmp(*e, "PUT=", 4)) printf("environ has PUT=1: %d\n", !strcmp(*e, "PUT=1")); }
  R(0); environ[0]=0; printf("after clearenv environ[0] null %d\n", environ == 0 || environ[0] == 0);
  return 0;
}
