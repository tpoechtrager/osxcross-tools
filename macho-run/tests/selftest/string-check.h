/* What string-mem.c and string-str.c share: calls that the compiler does not know, buffers between pages without access,
   and on x86_64 a second run without AVX2. The exit status of a failed check is 1, with the check on stdout. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define SIZE 65536 /* a multiple of every page size */
/* A function that the compiler does not know: no built-in, no constant fold. */
#define OPAQUE(f) (*(__typeof__(&f) volatile*)&opaque_##f)
#define DECLARE(f) static __typeof__(&f) opaque_##f = f

#define CHECK(ok) check((ok), #ok, __LINE__)
static unsigned long checks;

static void check(int ok, const char* what, int line) {
  checks++;
  if (!ok) {
    printf("line %d: %s (check %lu)\n", line, what, checks);
    exit(1);
  }
}

static unsigned seed = 131;

static unsigned rnd(void) {
  seed = seed * 1664525u + 1013904223u;
  return seed >> 8;
}

/* SIZE bytes; the pages before and after them have no access. */
static char* guarded(void) {
  char* p = mmap(0, 3 * SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);

  if (p == MAP_FAILED || mprotect(p, SIZE, PROT_NONE) || mprotect(p + 2 * SIZE, SIZE, PROT_NONE)) {
    printf("mmap failed\n");
    exit(2);
  }
  return p + SIZE;
}

static void run_checks(void);

int main(void) {
  run_checks();
#ifdef __x86_64__
  /* cpu-x86_64.c. Under Unicorn there is no AVX2 and the first run was the baseline already. */
  extern unsigned mrun_avx2_state;
  extern int mrun_has_avx2(void);

  if (getenv("HOST_AVX2"))
    CHECK(mrun_avx2_state >= 2);
  if (getenv("HOST_AVX512"))
    CHECK(mrun_avx2_state == 3);
  const unsigned detected = mrun_avx2_state;
  for (unsigned level = detected; level > 1; --level) {
    printf("level %u passed, testing %s\n", level, level == 3 ? "AVX2" : "SSSE3");
    mrun_avx2_state = level - 1;
    CHECK(mrun_has_avx2() == (level == 3));
    run_checks();
    CHECK(mrun_avx2_state == level - 1);
  }
  mrun_avx2_state = 0;
  CHECK(mrun_has_avx2() == (detected >= 2));
  CHECK(mrun_avx2_state == detected);
#endif
  printf("%lu checks passed\n", checks);
  return 0;
}
