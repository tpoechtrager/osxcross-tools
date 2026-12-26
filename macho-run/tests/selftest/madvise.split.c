//--- madvise.c
/* madvise as on macOS 26 (madvise.expected): MADV_DONTNEED, MADV_FREE, MADV_FREE_REUSABLE and the other advice keep
   the contents of the pages, MADV_ZERO zeroes the whole pages of the range, MADV_PAGEOUT is ENOTSUP and unknown advice
   EINVAL. The address is rounded down to a page; a range with a page that is not mapped is EINVAL. Not compared:
   read-only memory and private file mappings (macOS: EPERM and ENOTSUP for some advice). */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static size_t pg;

static const char* state(const unsigned char* p, size_t n, unsigned char v)
{
  size_t same = 0, zero = 0;

  for (size_t i = 0; i < n; i++)
    {
      same += p[i] == v;
      zero += p[i] == 0;
    }
  return same == n ? "kept" : zero == n ? "zero" : "mixed";
}

static void advise(const char* name, int advice, int flags)
{
  unsigned char* p = mmap(0, 8 * pg, PROT_READ | PROT_WRITE, flags | MAP_ANON, -1, 0);

  memset(p, 0xa5, 8 * pg);
  errno = 0;
  int r = madvise(p + 2 * pg, 3 * pg, advice);
  printf("%s %s: %d %d range %s before %s after %s", flags & MAP_SHARED ? "shared" : "private", name, r, errno,
         state(p + 2 * pg, 3 * pg, 0xa5), state(p, 2 * pg, 0xa5), state(p + 5 * pg, 3 * pg, 0xa5));
  memset(p + 2 * pg, 0x5a, 3 * pg);
  printf(", written %s\n", state(p + 2 * pg, 3 * pg, 0x5a));
  munmap(p, 8 * pg);
}

static void call(const char* what, unsigned char* p, size_t n, int advice)
{
  errno = 0;
  int r = madvise(p, n, advice);
  printf("%s: %d %d\n", what, r, errno);
}

int main(void)
{
  static const struct { const char* name; int advice; } advice[] = {
    {"MADV_NORMAL", MADV_NORMAL}, {"MADV_RANDOM", MADV_RANDOM}, {"MADV_SEQUENTIAL", MADV_SEQUENTIAL},
    {"MADV_WILLNEED", MADV_WILLNEED}, {"MADV_DONTNEED", MADV_DONTNEED}, {"MADV_FREE", MADV_FREE},
    {"MADV_ZERO_WIRED_PAGES", MADV_ZERO_WIRED_PAGES}, {"MADV_FREE_REUSABLE", MADV_FREE_REUSABLE},
    {"MADV_FREE_REUSE", MADV_FREE_REUSE}, {"MADV_CAN_REUSE", MADV_CAN_REUSE}, {"MADV_PAGEOUT", 10},
    {"MADV_ZERO", 11}, {"12", 12}, {"99", 99}, {"-1", -1}};
  unsigned char* p;

  pg = (size_t)getpagesize();
  for (size_t i = 0; i < sizeof advice / sizeof advice[0]; i++)
    advise(advice[i].name, advice[i].advice, MAP_PRIVATE);
  advise("MADV_DONTNEED", MADV_DONTNEED, MAP_SHARED);
  advise("MADV_FREE_REUSABLE", MADV_FREE_REUSABLE, MAP_SHARED);
  advise("MADV_ZERO", 11, MAP_SHARED);

  p = mmap(0, 4 * pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  memset(p, 0x11, 4 * pg);
  errno = 0;
  int r1 = madvise(p, 4 * pg, MADV_FREE_REUSABLE), r2 = madvise(p, 4 * pg, MADV_FREE_REUSE);
  printf("MADV_FREE_REUSABLE, then MADV_FREE_REUSE: %d %d %d %s\n", r1, r2, errno, state(p, 4 * pg, 0x11));
  call("unaligned MADV_DONTNEED", p + 1, pg, MADV_DONTNEED);
  call("unaligned 99", p + 1, pg, 99);
  call("length 0", p, 0, MADV_DONTNEED);
  call("length 0, 99", p, 0, 99);
  call("length 3", p, 3, MADV_DONTNEED);
  printf("  first page %s\n", state(p, pg, 0x11));
  call("unaligned MADV_ZERO, 10 bytes", p + 100, 10, 11);
  printf("  first page %s, second page %s\n", state(p, pg, 0x11), state(p + pg, pg, 0x11));
  memset(p, 0x11, 4 * pg);
  call("MADV_ZERO, 1 page from offset 100 of page 1", p + pg + 100, pg, 11);
  printf("  pages %s %s %s %s\n", state(p, pg, 0x11), state(p + pg, pg, 0x11), state(p + 2 * pg, pg, 0x11),
         state(p + 3 * pg, pg, 0x11));
  munmap(p + 2 * pg, 2 * pg);
  call("partly mapped MADV_DONTNEED", p, 4 * pg, MADV_DONTNEED);
  call("partly mapped MADV_ZERO", p, 4 * pg, 11);
  printf("  mapped part %s\n", state(p, pg, 0x11));
  munmap(p, 2 * pg);
  call("unmapped MADV_DONTNEED", p, pg, MADV_DONTNEED);
  call("unmapped MADV_NORMAL", p, pg, MADV_NORMAL);
  call("unmapped MADV_ZERO", p, pg, 11);
  call("unmapped 99", p, pg, 99);
  return 0;
}
//--- madvise.expected
private MADV_NORMAL: 0 0 range kept before kept after kept, written kept
private MADV_RANDOM: 0 0 range kept before kept after kept, written kept
private MADV_SEQUENTIAL: 0 0 range kept before kept after kept, written kept
private MADV_WILLNEED: 0 0 range kept before kept after kept, written kept
private MADV_DONTNEED: 0 0 range kept before kept after kept, written kept
private MADV_FREE: 0 0 range kept before kept after kept, written kept
private MADV_ZERO_WIRED_PAGES: 0 0 range kept before kept after kept, written kept
private MADV_FREE_REUSABLE: 0 0 range kept before kept after kept, written kept
private MADV_FREE_REUSE: 0 0 range kept before kept after kept, written kept
private MADV_CAN_REUSE: 0 0 range kept before kept after kept, written kept
private MADV_PAGEOUT: -1 45 range kept before kept after kept, written kept
private MADV_ZERO: 0 0 range zero before kept after kept, written kept
private 12: -1 22 range kept before kept after kept, written kept
private 99: -1 22 range kept before kept after kept, written kept
private -1: -1 22 range kept before kept after kept, written kept
shared MADV_DONTNEED: 0 0 range kept before kept after kept, written kept
shared MADV_FREE_REUSABLE: 0 0 range kept before kept after kept, written kept
shared MADV_ZERO: 0 0 range zero before kept after kept, written kept
MADV_FREE_REUSABLE, then MADV_FREE_REUSE: 0 0 0 kept
unaligned MADV_DONTNEED: 0 0
unaligned 99: -1 22
length 0: 0 0
length 0, 99: -1 22
length 3: 0 0
  first page kept
unaligned MADV_ZERO, 10 bytes: 0 0
  first page zero, second page kept
MADV_ZERO, 1 page from offset 100 of page 1: 0 0
  pages kept zero zero kept
partly mapped MADV_DONTNEED: -1 22
partly mapped MADV_ZERO: -1 22
  mapped part kept
unmapped MADV_DONTNEED: -1 22
unmapped MADV_NORMAL: -1 22
unmapped MADV_ZERO: -1 22
unmapped 99: -1 22
