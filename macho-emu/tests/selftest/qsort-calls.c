// qsort and heapsort call the comparison function with the same elements in the same order as on macOS 26, so equal
// elements end up in the same order. The hashes of the calls and of the result come from macOS 26 (x86_64).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned long long hash;
static void mix(unsigned v) { hash = (hash ^ v) * 1099511628211ull; }

struct e { int key, id; };
static int cmp(const void* a, const void* b)
{
  const struct e *x = a, *y = b;
  mix(x->id);
  mix(y->id);
  return (x->key > y->key) - (x->key < y->key);
}

// McIlroy's adversary decides the keys while qsort runs, which makes it give up partitioning and use heapsort.
static int val[2000], nsolid, candidate, gas;
static int adversary(const void* a, const void* b)
{
  int x = *(const int*)a, y = *(const int*)b;
  mix(x);
  mix(y);
  if (val[x] == gas && val[y] == gas)
    val[x == candidate ? x : y] = nsolid++;
  if (val[x] == gas)
    candidate = x;
  else if (val[y] == gas)
    candidate = y;
  return val[x] - val[y];
}

static int key(int pattern, int i, int n)
{
  switch (pattern) {
  case 0: return i;                      // sorted
  case 1: return n - i;                  // reversed
  case 2: return i == n - 1 ? 0 : i;     // one element out of place
  case 3: return i ^ 1;                  // neighbours swapped
  case 4: return i / 3;                  // sorted with equal elements
  default: return (i * 7919 + 13) % 17;  // many equal elements
  }
}

int main(int argc, char** argv)
{
  static const unsigned long long want[] = {
    0x1f26cf215fd93fbaull, 0xd52d2feed0dbfd07ull, 0x57890407f4a391b4ull, 0xf89204729f9f9e95ull,
    0xae91195b3e321cb8ull, 0xba1d9fe7e56ff9a4ull, 0x5738a25030242c7full, 0x53c649fc52abb1cbull,
    0x6a8ab59b5fa415b9ull};
  static const int sizes[] = {2, 7, 8, 29, 40, 41, 100, 1000};
  static struct e v[1000];
  static int w[2000];
  unsigned long long got[9];
  int k = 0;

  for (int heap = 0; heap < 2; heap++)
    for (int pattern = 0; pattern < 6; pattern += heap ? 5 : 1) {
      hash = 1469598103934665603ull;
      for (unsigned s = 0; s < sizeof sizes / sizeof *sizes; s++) {
        int n = sizes[s];
        for (int i = 0; i < n; i++) {
          v[i].key = key(pattern, i, n);
          v[i].id = i;
        }
        if (heap)
          heapsort(v, n, sizeof *v, cmp);
        else
          qsort(v, n, sizeof *v, cmp);
        for (int i = 0; i < n; i++)
          mix(v[i].id);
      }
      got[k++] = hash;
    }

  for (int i = 0; i < 2000; i++) {
    w[i] = i;
    val[i] = 2000;
  }
  gas = 2000;
  hash = 1469598103934665603ull;
  qsort(w, 2000, sizeof *w, adversary);
  for (int i = 0; i < 2000; i++)
    mix(w[i]);
  got[k++] = hash;

  int failed = 0;
  for (int i = 0; i < k; i++) {
    if (argc > 1 && !strcmp(argv[1], "print"))
      printf("0x%016llxull, ", got[i]);
    else if (got[i] != want[i]) {
      printf("%d: %016llx, want %016llx\n", i, got[i], want[i]);
      failed = 1;
    }
  }
  return failed;
}
