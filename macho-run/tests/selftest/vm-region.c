/* The address space as AddressSanitizer sees it: mach_vm_region_recurse and vm_region_recurse_64 list the
   mappings in ascending order (the program's code and data among them) and end with KERN_INVALID_ADDRESS;
   task_info(TASK_VM_INFO) gives the limits; MAP_FIXED works far outside the usual range of mmap, shows up as a
   region, and munmap removes it; __mmap and __munmap exist; sysconf(_SC_PAGESIZE) is the page size.
   FAR=<n>: the MAP_FIXED test reserves 2^n bytes instead of 1 MB (at most 1/4 of the free range) with
   MAP_NORESERVE, as the shadow memory of ASan does. With -DDYLD_LINKED (the program has a platform load command): a
   64-bit program for iOS and the other devices ends at 63 GB (MACH_VM_JUMBO_ADDRESS of xnu), and mmap stays below
   it. */
#include <TargetConditionals.h>
#include <mach/mach.h>
#include <ptrauth.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

/* <mach/mach_vm.h> is not in the iOS SDKs. */
kern_return_t mach_vm_region_recurse(vm_map_t, mach_vm_address_t*, mach_vm_size_t*, natural_t*,
                                     vm_region_recurse_info_t, mach_msg_type_number_t*);
void* __mmap(void*, size_t, int, int, int, off_t);
int __munmap(void*, size_t);

static int fails;
static int data_var = 1;
static unsigned sink;

#define CHECK(cond)                                         \
  do {                                                      \
    if (!(cond)) {                                          \
      printf("vm-region: line %d: %s\n", __LINE__, #cond);  \
      fails++;                                              \
    }                                                       \
  } while (0)

/* The region that contains A or follows it: 0 for KERN_SUCCESS. */
static int submap;

static kern_return_t region_at(uint64_t a, uint64_t* start, uint64_t* size, int* prot) {
  mach_vm_address_t addr = a;
  mach_vm_size_t sz = 0;
  natural_t depth = 0;
  vm_region_submap_short_info_data_64_t info;
  mach_msg_type_number_t count = VM_REGION_SUBMAP_SHORT_INFO_COUNT_64;
  kern_return_t k = mach_vm_region_recurse(mach_task_self(), &addr, &sz, &depth, (vm_region_recurse_info_t)&info,
                                           &count);

  if (k == KERN_SUCCESS) {
    *start = addr;
    *size = sz;
    *prot = info.protection;
    submap = info.is_submap;
  }

  return k;
}

static int contains(uint64_t s, uint64_t n, const void* p) {
  return (uint64_t)(uintptr_t)p >= s && (uint64_t)(uintptr_t)p < s + n;
}

int main(void) {
  long page = getpagesize();
  uint64_t a = 0, s, n, last_end = 0, max = 0, gap = 0, gap_size = 0;
  int prot, regions = 0, code = 0, data = 0;
  kern_return_t k;

  CHECK(sysconf(_SC_PAGESIZE) == page);

#ifdef TASK_VM_INFO
  {
    task_vm_info_data_t v;
    mach_msg_type_number_t c = TASK_VM_INFO_COUNT;

    CHECK(task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&v, &c) == KERN_SUCCESS);
    max = v.max_address;
    CHECK(v.min_address > 0 && v.min_address <= (uint64_t)(uintptr_t)ptrauth_strip((void*)main, ptrauth_key_asia));
#if defined(DYLD_LINKED) && TARGET_OS_IPHONE && !TARGET_OS_SIMULATOR && !TARGET_OS_MACCATALYST
    if (sizeof(void*) == 8)
      CHECK(max == 0xfc0000000ull);
#else
    if (sizeof(void*) == 8)
      CHECK(max >= 1ull << 36 && max <= 0x800000000000ull);
#endif
    else
      CHECK(max == (mach_vm_address_t)(1ull << 32)); /* 32 bits below iOS 5.0 */
  }
#endif
  if (!max)
    max = sizeof(void*) == 8 ? 1ull << 36 : 1ull << 32;

  /* Every region, in ascending order. */
  while ((k = region_at(a, &s, &n, &prot)) == KERN_SUCCESS && regions < 100000) {
    CHECK(s >= a || s + n > a);
    CHECK(s >= last_end && n > 0 && s % page == 0 && n % page == 0);
    if (contains(s, n, ptrauth_strip((void*)main, ptrauth_key_asia))) {
      code = 1;
      CHECK(prot & VM_PROT_EXECUTE);
    }
    if (contains(s, n, &data_var)) {
      data = 1;
      CHECK(prot & VM_PROT_WRITE);
    }
    /* ASan reads the start of every readable region (it looks for the Mach header of dyld). On macOS the start of
       the submap of the shared cache is not mapped. */
    if ((prot & VM_PROT_READ) && !submap)
      sink += *(volatile unsigned char*)(uintptr_t)s;
    if (s > last_end && s - last_end > gap_size) {
      gap = last_end;
      gap_size = s - last_end;
    }
    last_end = s + n;
    a = s + n;
    regions++;
  }
  CHECK(k == KERN_INVALID_ADDRESS);
  CHECK(regions > 2 && code && data);
  CHECK(last_end <= 0x800000000000ull);
  if (max > last_end && max - last_end > gap_size) {
    gap = last_end;
    gap_size = max - last_end;
  }

  {
    mach_vm_address_t addr = 0;
    mach_vm_size_t sz;
    natural_t depth = 0;
    vm_region_submap_info_data_64_t full;
    mach_msg_type_number_t count = VM_REGION_SUBMAP_INFO_COUNT_64;

    /* the full layout, and a count that is too small */
    CHECK(mach_vm_region_recurse(mach_task_self(), &addr, &sz, &depth, (vm_region_recurse_info_t)&full, &count) ==
          KERN_SUCCESS);
    CHECK(count == VM_REGION_SUBMAP_INFO_COUNT_64 && depth == 0 && !full.is_submap && sz > 0);
    count = 4;
    CHECK(mach_vm_region_recurse(mach_task_self(), &addr, &sz, &depth, (vm_region_recurse_info_t)&full, &count) ==
          KERN_INVALID_ARGUMENT);
  }
  {
    vm_address_t addr = (vm_address_t)(uintptr_t)&data_var;
    vm_size_t sz;
    natural_t depth = 0;
    vm_region_submap_short_info_data_64_t info;
    mach_msg_type_number_t count = VM_REGION_SUBMAP_SHORT_INFO_COUNT_64;

    CHECK(vm_region_recurse_64(mach_task_self(), &addr, &sz, &depth, (vm_region_recurse_info_t)&info, &count) ==
          KERN_SUCCESS);
    CHECK(contains(addr, sz, &data_var));
  }

  /* __mmap and __munmap */
  {
    char* p = __mmap(0, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);

    CHECK(p != MAP_FAILED);
    if (p != MAP_FAILED) {
      if (sizeof(void*) == 8)
        CHECK((uint64_t)(uintptr_t)p + page <= max);
      p[0] = 7;
      CHECK(region_at((uintptr_t)p, &s, &n, &prot) == KERN_SUCCESS && contains(s, n, p));
      CHECK(__munmap(p, page) == 0);
    }
  }

  /* MAP_FIXED in the middle of the largest free range, where mmap puts nothing by itself. */
  if (sizeof(void*) == 8) {
    uint64_t size = 1 << 20, at;
    int flags = MAP_FIXED | MAP_PRIVATE | MAP_ANON;
    char* p;

    if (getenv("FAR") && atoi(getenv("FAR")) > 20 && atoi(getenv("FAR")) < 48) {
      size = 1ull << atoi(getenv("FAR"));
      if (size > gap_size / 4)
        size = (gap_size / 4) & ~((1ull << 30) - 1);
      flags |= MAP_NORESERVE;
    }
    at = (gap + gap_size / 2) & ~((1ull << 30) - 1);
    p = mmap((void*)(uintptr_t)at, size, PROT_READ | PROT_WRITE, flags, -1, 0);
    CHECK(p == (char*)(uintptr_t)at);
    if (p == (char*)(uintptr_t)at) {
      p[0] = 1;
      p[size - 1] = 2;
      CHECK(p[0] == 1 && p[size - 1] == 2 && p[size / 2] == 0);
      /* macOS lists a large mapping in pieces of 128 MB */
      CHECK(region_at(at, &s, &n, &prot) == KERN_SUCCESS && s == at && n >= 1 << 20 &&
            prot == (VM_PROT_READ | VM_PROT_WRITE));
      /* the other pages keep their contents (the freed page reads zeros here, not always on macOS) */
      CHECK(madvise(p + size - page, page, MADV_DONTNEED) == 0 && p[0] == 1);
      p[size - 1] = 3;
      CHECK(p[size - 1] == 3);
      /* again over the first one: the new mapping replaces it */
      p = mmap((void*)(uintptr_t)at, page, PROT_READ, MAP_FIXED | MAP_PRIVATE | MAP_ANON, -1, 0);
      CHECK(p == (char*)(uintptr_t)at && p[0] == 0);
      CHECK(region_at(at, &s, &n, &prot) == KERN_SUCCESS && s == at && n == (uint64_t)page &&
            prot == VM_PROT_READ);
      CHECK(munmap(p, size) == 0);
      CHECK(region_at(at, &s, &n, &prot) != KERN_SUCCESS || s >= at + size);
    }
  }

  if (fails)
    return 1;
  printf("vm-region: %d regions, max_address 0x%llx\n", regions, (unsigned long long)max);
  return 0;
}
