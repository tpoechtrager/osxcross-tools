/* psort, psort_r, psort_b (without the blocks runtime: a global block), radixsort and sradixsort. The exit code is
   the line of the first failed check. */
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c)           \
  do {                     \
    if (!(c))              \
      exit(__LINE__ % 100 + 1); \
  } while (0)

static int cmp(const void* a, const void* b) {
  return *(const int*)a - *(const int*)b;
}

static int cmp_r(void* sign, const void* a, const void* b) {
  return *(int*)sign * cmp(a, b);
}

static int sorted(const int* v, int n, int sign) {
  for (int i = 1; i < n; i++)
    if (sign * (v[i] - v[i - 1]) < 0)
      return 0;
  return 1;
}

#define N 1000

static void fill(int* v) {
  for (int i = 0; i < N; i++)
    v[i] = (i * 7919) % 1009;
}

int main(void) {
  static int v[N];
  int down = -1;

  fill(v);
  psort(v, N, sizeof *v, cmp);
  CHECK(sorted(v, N, 1));
  fill(v);
  psort_r(v, N, sizeof *v, &down, cmp_r);
  CHECK(sorted(v, N, -1));
#ifdef __BLOCKS__
  fill(v);
  psort_b(v, N, sizeof *v, ^(const void* a, const void* b) {
    return cmp(a, b);
  });
  CHECK(sorted(v, N, 1));
#endif

  const unsigned char* s[] = {(const unsigned char*)"pear", (const unsigned char*)"Apple",
                              (const unsigned char*)"apple", (const unsigned char*)"fig",
                              (const unsigned char*)"figs", (const unsigned char*)""};
  CHECK(radixsort(s, 6, NULL, 0) == 0);
  CHECK(!strcmp((char*)s[0], "") && !strcmp((char*)s[1], "Apple") && !strcmp((char*)s[2], "apple"));
  CHECK(!strcmp((char*)s[3], "fig") && !strcmp((char*)s[4], "figs") && !strcmp((char*)s[5], "pear"));

  /* A table that ignores case; the end byte has to have the lowest or the highest weight. */
  unsigned char fold[UCHAR_MAX + 1];
  for (int i = 0; i <= UCHAR_MAX; i++)
    fold[i] = i >= 'A' && i <= 'Z' ? i + 32 : i;
  const unsigned char* t[] = {(const unsigned char*)"B:", (const unsigned char*)"a:x", (const unsigned char*)"C:"};
  fold[':'] = 0;
  fold[0] = 1;
  CHECK(sradixsort(t, 3, fold, ':') == 0);
  CHECK(t[0][0] == 'a' && t[1][0] == 'B' && t[2][0] == 'C');
  errno = 0;
  fold[':'] = 7;
  CHECK(radixsort(t, 3, fold, ':') == -1 && errno == EINVAL);
  return 0;
}
