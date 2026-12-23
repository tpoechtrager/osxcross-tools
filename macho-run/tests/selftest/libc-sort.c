// qsort, qsort_r, bsearch, heapsort and mergesort (the expected output, libc-sort.expected, is from macOS 26). Up to
// 7 elements qsort is an insertion sort: the order of equal elements and the number of calls of the comparison function
// are those of macOS. For more it is only checked that the result is sorted and a permutation; Apple's partitioning
// differs in the order of equal elements and in the calls.
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct rec { int key, seq; };
static long calls;

static int cmp_key(const void* a, const void* b)
{
  calls++;
  return ((const struct rec*)a)->key - ((const struct rec*)b)->key;
}

static int cmp_key_r(void* thunk, const void* a, const void* b)
{
  (*(long*)thunk)++;
  return ((const struct rec*)b)->key - ((const struct rec*)a)->key;
}

static int cmp_int(const void* a, const void* b)
{
  int x = *(const int*)a, y = *(const int*)b;
  return (x > y) - (x < y);
}

static uint32_t state;
static uint32_t next(void)
{
  state = state * 1664525u + 1013904223u;
  return state >> 8;
}

static uint32_t hash_recs(const struct rec* r, int n)
{
  uint32_t h = 2166136261u;
  for (int i = 0; i < n; i++)
    h = (h ^ (uint32_t)r[i].seq) * 16777619u;
  return h;
}

int main(void)
{
  static struct rec r[20000];
  static const int sizes[] = {0, 1, 2, 3, 6, 7, 8, 9, 20, 40, 41, 100, 333, 1000, 5000, 20000};
  static const int ranges[] = {1, 2, 5, 100, 1000000};

  for (unsigned si = 0; si < sizeof sizes / sizeof *sizes; si++)
    for (unsigned ri = 0; ri < sizeof ranges / sizeof *ranges; ri++)
      for (int pattern = 0; pattern < 3; pattern++)
        {
          int n = sizes[si];
          state = si * 100 + ri * 10 + pattern + 1;
          for (int i = 0; i < n; i++)
            {
              r[i].key = pattern == 0 ? (int)(next() % ranges[ri]) : pattern == 1 ? i * ranges[ri] % 1000 : (n - i) % ranges[ri];
              r[i].seq = i;
            }
          calls = 0;
          qsort(r, n, sizeof r[0], cmp_key);
          int sorted = 1;
          for (int i = 1; i < n; i++)
            sorted &= r[i - 1].key <= r[i].key;
          long long sum = 0, seqs = 0; /* long long: the same output with a 32-bit long */
          for (int i = 0; i < n; i++)
            {
              sum += r[i].key;
              seqs += r[i].seq;
            }
          printf("qsort n=%d range=%d pattern=%d: sorted %d keysum %lld seqsum %lld", n, ranges[ri], pattern, sorted, sum, seqs);
          if (n < 8)
            printf(" calls %ld hash %08x", calls, hash_recs(r, n));
          printf("\n");
        }
  /* qsort_r: the thunk comes first, descending order here */
  state = 99;
  for (int i = 0; i < 50; i++)
    {
      r[i].key = (int)(next() % 10);
      r[i].seq = i;
    }
  long thunk = 0;
  qsort_r(r, 50, sizeof r[0], &thunk, cmp_key_r);
  int desc = 1;
  for (int i = 1; i < 50; i++)
    desc &= r[i - 1].key >= r[i].key;
  printf("qsort_r: calls>0 %d descending %d first key %d last key %d\n", thunk > 0, desc, r[0].key, r[49].key);
  /* bsearch with duplicates */
  int v[] = {0, 1, 2, 2, 3, 4, 5, 6, 7, 8, 9, 9, 9};
  int n = sizeof v / sizeof *v;
  for (int key = -1; key <= 10; key++)
    {
      int* f = bsearch(&key, v, n, sizeof v[0], cmp_int);
      printf("bsearch %d -> %ld\n", key, f ? (long)(f - v) : -1L);
    }
  printf("bsearch n=0 -> %d\n", bsearch(&n, v, 0, sizeof v[0], cmp_int) == 0);
  /* heapsort and mergesort of distinct keys */
  int w[16];
  for (int i = 0; i < 16; i++)
    w[i] = (i * 5 + 1) % 16;
  printf("heapsort -> %d:", heapsort(w, 16, sizeof w[0], cmp_int));
  for (int i = 0; i < 16; i++)
    printf(" %d", w[i]);
  printf("\n");
  for (int i = 0; i < 16; i++)
    w[i] = (i * 7 + 3) % 16;
  printf("mergesort -> %d:", mergesort(w, 16, sizeof w[0], cmp_int));
  for (int i = 0; i < 16; i++)
    printf(" %d", w[i]);
  printf("\n");
  state = 5;
  for (int i = 0; i < 500; i++)
    {
      r[i].key = (int)(next() % 20);
      r[i].seq = i;
    }
  int rc = mergesort(r, 500, sizeof r[0], cmp_key);
  int stable = 1;
  for (int i = 1; i < 500; i++)
    stable &= r[i - 1].key < r[i].key || (r[i - 1].key == r[i].key && r[i - 1].seq < r[i].seq);
  printf("mergesort of records -> %d stable %d\n", rc, stable);
  return 0;
}
