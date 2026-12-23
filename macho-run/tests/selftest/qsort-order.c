// qsort leaves elements that compare equal in the order of Darwin's qsort (the FreeBSD algorithm), which Apple's tools
// show in their output (nm, strip, size). The hashes of the resulting orders come from macOS 26 (x86_64).
#include <stdio.h>
#include <stdlib.h>
struct e { int key, id; };
static int cmp(const void* a, const void* b) { return ((const struct e*)a)->key - ((const struct e*)b)->key; }
int main(void) {
  static const int sizes[] = {2, 5, 6, 7, 8, 20, 41, 100, 1000};
  static const unsigned long long want[] = {0x9a691200c548b748ull, 0x41afd389aa8b2581ull, 0x4dab9ba9545ba5caull,
    0x742359a07a0090daull, 0x4ff8120af70013c1ull, 0x2354cff66f3c6f0dull, 0x35c24be95ff7d0adull, 0x292d40fe99f97067ull,
    0xcbcb07e4a7a079b3ull};
  static struct e v[1000];
  for (unsigned s = 0; s < sizeof sizes / sizeof sizes[0]; s++) {
    int n = sizes[s];
    unsigned x = 12345 + n;
    for (int i = 0; i < n; i++) { x = x * 1103515245u + 12345u; v[i].key = (x >> 16) % 7; v[i].id = i; }
    qsort(v, n, sizeof v[0], cmp);
    unsigned long long h = 1469598103934665603ull;
    for (int i = 0; i < n; i++) h = (h ^ (unsigned)v[i].id) * 1099511628211ull;
    for (int i = 1; i < n; i++) if (v[i - 1].key > v[i].key) return 1;
    if (h != want[s]) { printf("n=%d: %016llx, want %016llx\n", n, h, want[s]); return 2 + s; }
  }
  puts("qsort-order: ok");
  return 0;
}
