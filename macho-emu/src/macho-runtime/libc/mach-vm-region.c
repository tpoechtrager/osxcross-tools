/* mach_vm_region_recurse and vm_region_recurse_64: the mappings of the program as the loader sees them (with
   --native the mappings of the helper process that runs it, see src/loader/syscalls/vm-region.cpp). There are no
   submaps and no shared cache: every region has depth 0. The counters of resident, shared and dirty pages are 0. */
#include <mach/vm_inherit.h>
#include <mach/vm_prot.h>
#include <mach/vm_region.h>
#include <stdint.h>
#include <string.h>

typedef unsigned int port_t;

#define KERN_OK 0
#define KERN_INVALID_ADDRESS 1
#define KERN_INVALID_ARGUMENT 4

extern long emu_vm_query(long what, unsigned long addr, uint64_t* block);
extern port_t mach_task_self_;

/* The region that contains *ADDR or the next one above it. COUNT selects the layout of INFO as in XNU:
   vm_region_submap_info_64 (a version that fits) or vm_region_submap_short_info_64. */
static int region(port_t task, uint64_t* addr, uint64_t* size, unsigned* depth, int* info, unsigned* count) {
  uint64_t b[3];
  vm_region_submap_info_data_64_t full;

  if (task != mach_task_self_)
    return KERN_INVALID_ARGUMENT;
  if (*count < VM_REGION_SUBMAP_SHORT_INFO_COUNT_64)
    return KERN_INVALID_ARGUMENT;
  if (*addr != (unsigned long)*addr || emu_vm_query(0, (unsigned long)*addr, b) != 0)
    return KERN_INVALID_ADDRESS;

  *addr = b[0];
  *size = b[1] - b[0];
  *depth = 0;
  memset(&full, 0, sizeof full);
  full.protection = (vm_prot_t)b[2];
  full.max_protection = VM_PROT_ALL;
  full.inheritance = VM_INHERIT_COPY;
  full.ref_count = 1;
  full.share_mode = SM_PRIVATE;

  if (*count >= VM_REGION_SUBMAP_INFO_V0_COUNT_64) {
    unsigned n = *count >= VM_REGION_SUBMAP_INFO_V3_COUNT_64   ? VM_REGION_SUBMAP_INFO_V3_COUNT_64
                 : *count >= VM_REGION_SUBMAP_INFO_V2_COUNT_64 ? VM_REGION_SUBMAP_INFO_V2_COUNT_64
                 : *count >= VM_REGION_SUBMAP_INFO_V1_COUNT_64 ? VM_REGION_SUBMAP_INFO_V1_COUNT_64
                                                               : VM_REGION_SUBMAP_INFO_V0_COUNT_64;
    memcpy(info, &full, n * sizeof(natural_t));
    *count = n;
  } else {
    vm_region_submap_short_info_data_64_t s;

    memset(&s, 0, sizeof s);
    s.protection = full.protection;
    s.max_protection = full.max_protection;
    s.inheritance = full.inheritance;
    s.ref_count = full.ref_count;
    s.share_mode = full.share_mode;
    memcpy(info, &s, sizeof s);
    *count = VM_REGION_SUBMAP_SHORT_INFO_COUNT_64;
  }

  return KERN_OK;
}

int mach_vm_region_recurse(port_t task, uint64_t* addr, uint64_t* size, unsigned* depth, int* info,
                           unsigned* count) {
  return region(task, addr, size, depth, info, count);
}

/* vm_address_t and vm_size_t: 32 or 64 bit, as the architecture. */
int vm_region_recurse_64(port_t task, unsigned long* addr, unsigned long* size, unsigned* depth, int* info,
                         unsigned* count) {
  uint64_t a = *addr, s;
  int r = region(task, &a, &s, depth, info, count);

  if (r == KERN_OK) {
    if (a != (unsigned long)a)
      return KERN_INVALID_ADDRESS;
    *addr = (unsigned long)a;
    *size = (unsigned long)s;
  }

  return r;
}
