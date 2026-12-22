/* Where mmap puts the mappings of a 64-bit program. The first ones lie below 64 GB, as on macOS. An arm64 program
   finds no free range from 64 GB to 448 GB in mach_vm_region_recurse: AddressSanitizer looks for a free range for
   its shadow memory this way and must not take the rest of the range of mmap. A MAP_FIXED mapping that crosses the
   end of that range is never given out again, and programs that need more than 64 GB still get it. */
#include <mach/mach.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/mman.h>

kern_return_t mach_vm_region_recurse(vm_map_t, mach_vm_address_t*, mach_vm_size_t*, natural_t*,
                                     vm_region_recurse_info_t, mach_msg_type_number_t*);

#define GB (1ull << 30)

static int fails;

#define CHECK(cond)                                         \
  do {                                                      \
    if (!(cond)) {                                          \
      printf("mem-layout: line %d: %s\n", __LINE__, #cond); \
      fails++;                                              \
    }                                                       \
  } while (0)

static char* map(uint64_t at, uint64_t size) {
  return mmap((void*)(uintptr_t)at, size, PROT_READ | PROT_WRITE,
              MAP_PRIVATE | MAP_ANON | MAP_NORESERVE | (at ? MAP_FIXED : 0), -1, 0);
}

#ifdef __arm64__
/* No part of [from, to) is free. FROM may lie in the middle of a region. */
static void covered(uint64_t from, uint64_t to) {
  while (from < to) {
    mach_vm_address_t a = from;
    mach_vm_size_t n = 0;
    natural_t depth = 0;
    vm_region_submap_short_info_data_64_t info;
    mach_msg_type_number_t count = VM_REGION_SUBMAP_SHORT_INFO_COUNT_64;
    kern_return_t k = mach_vm_region_recurse(mach_task_self(), &a, &n, &depth, (vm_region_recurse_info_t)&info, &count);

    CHECK(k == KERN_SUCCESS && a <= from && a + n > from);
    if (k != KERN_SUCCESS || a > from || a + n <= from)
      return;
    from = a + n;
  }
}
#endif

int main(void) {
  char* block[64];
  char *p, *fixed;
  int n = 0;

  if (sizeof(void*) != 8) {
    printf("mem-layout: ok\n");
    return 0;
  }

  p = map(0, GB);
  CHECK(p != MAP_FAILED && (uintptr_t)p > 4 * GB && (uintptr_t)p + GB <= 64 * GB);

#ifdef __arm64__
  covered(64 * GB, 448 * GB);
  covered(100 * GB, 448 * GB);
  {
    char* q = map(80 * GB, GB); /* a mapping in the middle of it */

    if (q != MAP_FAILED) {
      q[0] = 1;
      covered(64 * GB, 448 * GB);
      covered(79 * GB, 448 * GB);
      covered(82 * GB, 448 * GB);
      CHECK(munmap(q, GB) == 0);
    }
  }
#endif

  /* The range of mmap ends at 252 GB. With --native the helper lies at 256 GB. */
  fixed = map(240 * GB, 15 * GB);
  CHECK(fixed == (char*)(uintptr_t)(240 * GB));
  if (fixed != MAP_FAILED) {
    fixed[0] = 1;
    fixed[15 * GB - 1] = 2;
  }

  while (n < 64 && (block[n] = map(0, 8 * GB)) != MAP_FAILED) {
    CHECK((uintptr_t)block[n] + 8 * GB <= 240 * GB || (uintptr_t)block[n] >= 255 * GB);
    block[n][0] = block[n][8 * GB - 1] = (char)(n + 3);
    n++;
  }
  CHECK(n >= 24);
  for (int i = 0; i < n; i++) {
    CHECK(block[i][0] == (char)(i + 3) && block[i][8 * GB - 1] == (char)(i + 3));
    CHECK(munmap(block[i], 8 * GB) == 0);
  }
  if (fixed != MAP_FAILED) {
    CHECK(fixed[0] == 1 && fixed[15 * GB - 1] == 2);
    /* again over a part of it, then a new mapping where the first one was */
    CHECK(map(250 * GB, 4 * GB) == (char*)(uintptr_t)(250 * GB));
    CHECK(((char*)(uintptr_t)(250 * GB))[0] == 0 && fixed[0] == 1 && fixed[15 * GB - 1] == 2);
    CHECK(munmap(fixed, 15 * GB) == 0);
    CHECK(map(240 * GB, 15 * GB) == fixed && fixed[0] == 0 && fixed[15 * GB - 1] == 0);
  }

  if (fails)
    return 1;
  printf("mem-layout: ok\n");
  return 0;
}
