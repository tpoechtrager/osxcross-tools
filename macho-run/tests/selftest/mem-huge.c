/* Sizes of 4 GB and more. A 32-bit macho-run has no room for them: mmap must fail then, not map the low 32 bits.
   read and write of more than INT_MAX bytes fail with EINVAL, as on macOS. */
#include <errno.h>
#include <sys/mman.h>
#include <unistd.h>

int main(void)
{
  const size_t n = (4ull << 30) + 0x4000;
  char *p = mmap(0, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  static char b[4];

  if (p == MAP_FAILED) {
    if (errno != ENOMEM) return 1;
  } else {
    p[0] = 1;
    p[n - 1] = 2;
    if (p[0] != 1 || p[n - 1] != 2) return 2;
  }
  if (read(0, b, 4ull << 30) != -1 || errno != EINVAL) return 3;
  if (write(1, b, (4ull << 30) + 4) != -1 || errno != EINVAL) return 4;
  return 0;
}
