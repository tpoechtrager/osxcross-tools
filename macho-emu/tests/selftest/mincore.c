/* mincore reports the pages that the program has written as resident (macOS reports pages that were never touched as
   not resident, the emulator reports all as resident: not compared), also for an address that is not page aligned,
   and mlock and munlock succeed (checked against macOS 26). */
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

int main(void)
{
  size_t pg = (size_t)getpagesize();
  char* p = mmap(0, 4 * pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  char vec[8] = {0};

  if (p != MAP_FAILED)
    memset(p, 1, 4 * pg);
  if (p == MAP_FAILED || mincore(p, 4 * pg, vec) != 0)
    return 1;
  for (int i = 0; i < 4; i++)
    if (!(vec[i] & 1))
      return 2;
  if (mincore(p + 1, pg, vec) != 0 || !(vec[0] & 1) || !(vec[1] & 1)) /* the range touches two pages */
    return 3;
  if (mlock(p, pg) != 0 || munlock(p, pg) != 0)
    return 4;
  puts("mincore ok");
  return 0;
}
