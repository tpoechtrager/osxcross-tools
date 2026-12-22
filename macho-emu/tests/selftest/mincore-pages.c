// mincore: one byte per page and no error for any range, as Darwin. The expected output, mincore-pages.expected, is from
// macOS 26. A page that was only read has another value there (0x83) than the loader reports, so the program writes
// the pages it touches.
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static void show(const char* what, int r, const char* v, int n)
{
  printf("%s: %d errno %d:", what, r, r ? errno : 0);

  for (int i = 0; i < n; i++)
    printf(" %#x", (unsigned char)v[i]);

  printf("\n");
}

int main(void)
{
  long ps = getpagesize();
  char v[16];
  char* m = mmap(0, 8 * ps, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);

  memset(v, 0x55, sizeof v);
  show("untouched", mincore(m, 8 * ps, v), v, 8);
  m[ps] = 1;
  m[3 * ps] = 1;
  memset(v, 0x55, sizeof v);
  show("two pages written", mincore(m, 8 * ps, v), v, 8);
  memset(v, 0x55, sizeof v);
  show("unaligned address", mincore(m + 1, ps, v), v, 2);
  munmap(m + 6 * ps, ps);
  memset(v, 0x55, sizeof v);
  show("hole", mincore(m + 5 * ps, 3 * ps, v), v, 3);
  memset(v, 0x55, sizeof v);
  show("length 0", mincore(m, 0, v), v, 1);
  memset(v, 0x55, sizeof v);
  show("address not mapped", mincore((void*)(ps * 16), ps, v), v, 1);
  return 0;
}
