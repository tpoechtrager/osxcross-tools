/* A reservation of 4 TB without access far from the range of mmap, parts of which are mapped again with MAP_FIXED,
   protected and unmapped, as the allocator of AddressSanitizer does with its 4 TB at 0x600000000000. Under Unicorn
   each such change took about 15 s per terabyte of the reservation. A read of the part without access faults. */
#include <mach/mach.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

kern_return_t mach_vm_region_recurse(vm_map_t, mach_vm_address_t*, mach_vm_size_t*, natural_t*,
                                     vm_region_recurse_info_t, mach_msg_type_number_t*);

static int fails;
static sigjmp_buf jb;

#define CHECK(cond)                                         \
  do {                                                      \
    if (!(cond)) {                                          \
      printf("vm-reserve: line %d: %s\n", __LINE__, #cond); \
      fails++;                                              \
    }                                                       \
  } while (0)

static void on_fault(int sig) {
  siglongjmp(jb, sig);
}

static int region_at(uint64_t at, uint64_t* start, uint64_t* size, int* prot) {
  mach_vm_address_t a = at;
  mach_vm_size_t n = 0;
  natural_t depth = 0;
  vm_region_submap_short_info_data_64_t info;
  mach_msg_type_number_t count = VM_REGION_SUBMAP_SHORT_INFO_COUNT_64;
  kern_return_t k = mach_vm_region_recurse(mach_task_self(), &a, &n, &depth, (vm_region_recurse_info_t)&info, &count);

  *start = a;
  *size = n;
  *prot = info.protection;
  return k;
}

int main(void) {
  const uint64_t base = 0x600000000000ull, size = 1ull << 42, chunk = 1ull << 20;
  uint64_t s, n;
  int prot;
  char* p;

  if (sizeof(void*) == 8) { /* a host with 39-bit addresses (some aarch64 kernels) has no room for it */
    task_vm_info_data_t v;
    mach_msg_type_number_t c = TASK_VM_INFO_COUNT;

    CHECK(task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&v, &c) == KERN_SUCCESS);
    if (v.max_address < base + size) {
      printf("vm-reserve: ok\n");
      return 0;
    }
  } else {
    printf("vm-reserve: ok\n");
    return 0;
  }

  p = mmap((void*)base, size, PROT_NONE, MAP_FIXED | MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
  CHECK(p == (char*)base);
  if (p != (char*)base)
    return 1;

  /* 64 regions of 1 MB, 64 GB apart, as the size classes of the allocator */
  for (int i = 0; i < 64; i++) {
    char* q = mmap(p + ((uint64_t)i << 36), chunk, PROT_READ | PROT_WRITE, MAP_FIXED | MAP_PRIVATE | MAP_ANON, -1, 0);

    CHECK(q == p + ((uint64_t)i << 36));
    q[0] = (char)i;
    q[chunk - 1] = (char)i;
  }
  for (int i = 0; i < 64; i++)
    CHECK(p[(uint64_t)i << 36] == (char)i && p[((uint64_t)i << 36) + chunk - 1] == (char)i);

  CHECK(region_at(base + (5ull << 36), &s, &n, &prot) == KERN_SUCCESS && s == base + (5ull << 36) && n == chunk &&
        prot == (VM_PROT_READ | VM_PROT_WRITE));
  CHECK(region_at(base + (5ull << 36) + chunk, &s, &n, &prot) == KERN_SUCCESS &&
        s == base + (5ull << 36) + chunk && prot == VM_PROT_NONE);

  /* mprotect of a page in the middle of a region, and of a part of the reservation */
  CHECK(mprotect(p + (3ull << 36) + 4096 * 4, 4096, PROT_READ) == 0);
  CHECK(region_at(base + (3ull << 36) + 4096 * 4, &s, &n, &prot) == KERN_SUCCESS && prot == VM_PROT_READ);
  CHECK(p[(3ull << 36)] == 3);
  CHECK(mprotect(p + (1ull << 41), 1ull << 30, PROT_READ | PROT_WRITE) == 0);
  p[(1ull << 41) + 12345] = 9;
  CHECK(p[(1ull << 41) + 12345] == 9 && p[(1ull << 41) + (1ull << 30) - 1] == 0);

  /* the reservation itself has no access */
  signal(SIGSEGV, on_fault);
  signal(SIGBUS, on_fault);
  {
    volatile char* r = p + (7ull << 36) + chunk + 4096;
    int sig = sigsetjmp(jb, 1);

    if (sig == 0) {
      (void)*r;
      CHECK(!"read without access");
    } else
      CHECK(sig == SIGSEGV || sig == SIGBUS);
  }

  /* munmap of one region, then of everything */
  CHECK(munmap(p + (2ull << 36), chunk) == 0);
  CHECK(region_at(base + (2ull << 36), &s, &n, &prot) != KERN_SUCCESS || s > base + (2ull << 36));
  CHECK(munmap(p, size) == 0);
  CHECK(region_at(base, &s, &n, &prot) != KERN_SUCCESS || s >= base + size);

  if (fails)
    return 1;
  printf("vm-reserve: ok\n");
  return 0;
}
