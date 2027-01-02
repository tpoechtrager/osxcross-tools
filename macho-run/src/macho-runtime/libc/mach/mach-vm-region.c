/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* mach_vm_region_recurse and vm_region_recurse_64: the mappings of the program as the loader sees them (with
   --native the mappings of the helper process that runs it, see src/loader/syscalls/memory/vm-region.cpp). There are no
   submaps and no shared cache: every region has depth 0. The counters of resident, shared and dirty pages are 0. */
#include <mach/vm_types.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

typedef unsigned int port_t;

#define KERN_OK 0
#define KERN_INVALID_ADDRESS 1
#define KERN_INVALID_ARGUMENT 4
#define KERN_FAILURE 5

/* vm_region_submap_info_64 of <mach/vm_region.h> in its latest version (V3), which older SDKs do not have yet,
   and the counts of its versions in 32-bit words. The short layout is the first fields up to ref_count, then
   shadow_depth to flags. */
#pragma pack(push, 4)
struct submap_info {
  int protection, max_protection, inheritance;
  uint64_t offset;
  unsigned user_tag, pages_resident, pages_shared_now_private, pages_swapped_out, pages_dirtied, ref_count;
  unsigned short shadow_depth;
  unsigned char external_pager, share_mode;
  int is_submap, behavior;
  unsigned object_id;
  unsigned short user_wired_count, flags;
  unsigned pages_reusable;    /* V1 */
  uint64_t object_id_full;    /* V2 */
  unsigned pages_wired;       /* V3 */
  unsigned short wire_tag, padding;
};
struct submap_short_info {
  int protection, max_protection, inheritance;
  uint64_t offset;
  unsigned user_tag, ref_count;
  unsigned short shadow_depth;
  unsigned char external_pager, share_mode;
  int is_submap, behavior;
  unsigned object_id;
  unsigned short user_wired_count, flags;
};
#pragma pack(pop)

enum { COUNT_V0 = 16, COUNT_V1 = 17, COUNT_V2 = 19, COUNT_V3 = 21, COUNT_SHORT = 12 };
enum { SHARE_PRIVATE = 2, INHERIT_COPY = 1, PROT_ALL = 7 }; /* SM_PRIVATE, VM_INHERIT_COPY, VM_PROT_ALL */

extern long mrun_vm_query(long what, unsigned long addr, uint64_t* block);
extern port_t mach_task_self_;

/* The region that contains *ADDR or the next one above it. COUNT selects the layout of INFO as in XNU:
   vm_region_submap_info_64 (the newest version that fits) or vm_region_submap_short_info_64. */
static int region(port_t task, uint64_t* addr, uint64_t* size, unsigned* depth, int* info, unsigned* count) {
  uint64_t b[3];
  struct submap_info full;

  if (task != mach_task_self_)
    return KERN_INVALID_ARGUMENT;
  if (*count < COUNT_SHORT)
    return KERN_INVALID_ARGUMENT;
  if (*addr != (unsigned long)*addr || mrun_vm_query(0, (unsigned long)*addr, b) != 0)
    return KERN_INVALID_ADDRESS;

  *addr = b[0];
  *size = b[1] - b[0];
  *depth = 0;
  memset(&full, 0, sizeof full);
  full.protection = (int)b[2];
  full.max_protection = PROT_ALL;
  full.inheritance = INHERIT_COPY;
  full.ref_count = 1;
  full.share_mode = SHARE_PRIVATE;

  if (*count >= COUNT_V0) {
    unsigned n = *count >= COUNT_V3 ? COUNT_V3 : *count >= COUNT_V2 ? COUNT_V2 : *count >= COUNT_V1 ? COUNT_V1 : COUNT_V0;

    memcpy(info, &full, n * 4);
    *count = n;
  } else {
    struct submap_short_info s;

    memset(&s, 0, sizeof s);
    s.protection = full.protection;
    s.max_protection = full.max_protection;
    s.inheritance = full.inheritance;
    s.ref_count = full.ref_count;
    s.share_mode = full.share_mode;
    memcpy(info, &s, sizeof s);
    *count = COUNT_SHORT;
  }

  return KERN_OK;
}

/* mach_vm_address_t and mach_vm_size_t have 32 bits below iOS 5.0, else 64. */
int mach_vm_region_recurse(port_t task, mach_vm_address_t* addr, mach_vm_size_t* size, unsigned* depth, int* info,
                           unsigned* count) {
  uint64_t a = *addr, s;
  int r = region(task, &a, &s, depth, info, count);

  if (r == KERN_OK) {
    *addr = a;
    *size = s;
  }

  return r;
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

/* vm_region_basic_info_64 of <mach/vm_region.h>. */
#pragma pack(push, 4)
struct basic_info_64 {
  int protection, max_protection, inheritance, is_submap, reserved;
  uint64_t offset;
  int behavior;
  unsigned short user_wired_count;
};
#pragma pack(pop)

enum { BASIC_INFO_64 = 9, COUNT_BASIC_64 = sizeof(struct basic_info_64) / 4 };

static int basic_region(port_t task, uint64_t* addr, uint64_t* size, int flavor, int* info, unsigned* count,
                        port_t* object) {
  struct submap_short_info s;
  struct basic_info_64 b;
  unsigned depth = 0, n = COUNT_SHORT;

  if (flavor != BASIC_INFO_64 && flavor != BASIC_INFO_64 + 1) /* and VM_REGION_BASIC_INFO */
    return KERN_INVALID_ARGUMENT;
  if (*count < COUNT_BASIC_64)
    return KERN_INVALID_ARGUMENT;

  int r = region(task, addr, size, &depth, (int*)&s, &n);

  if (r != KERN_OK)
    return r;
  memset(&b, 0, sizeof b);
  b.protection = s.protection;
  b.max_protection = s.max_protection;
  b.inheritance = s.inheritance;
  memcpy(info, &b, sizeof b);
  *count = COUNT_BASIC_64;
  *object = 0;
  return KERN_OK;
}

int mach_vm_region(port_t task, mach_vm_address_t* addr, mach_vm_size_t* size, int flavor, int* info, unsigned* count,
                   port_t* object) {
  uint64_t a = *addr, s;
  int r = basic_region(task, &a, &s, flavor, info, count, object);

  if (r == KERN_OK) {
    *addr = a;
    *size = s;
  }

  return r;
}

/* vm_address_t and vm_size_t, as for vm_region_recurse_64. */
int vm_region_64(port_t task, unsigned long* addr, unsigned long* size, int flavor, int* info, unsigned* count,
                 port_t* object) {
  uint64_t a = *addr, s;
  int r = basic_region(task, &a, &s, flavor, info, count, object);

  if (r == KERN_OK) {
    if (a != (unsigned long)a)
      return KERN_INVALID_ADDRESS;
    *addr = (unsigned long)a;
    *size = (unsigned long)s;
  }

  return r;
}

/* Only the own task can be named. */
int task_for_pid(port_t task, int pid, port_t* out) {
  if (task != mach_task_self_ || pid != getpid())
    return KERN_FAILURE;
  *out = mach_task_self_;
  return KERN_OK;
}

/* Whether [addr, addr+size) is mapped with PROT throughout. */
int mrun_vm_accessible(uint64_t addr, uint64_t size, int prot) {
  uint64_t end = addr + size;

  if (end < addr)
    return 0;
  while (addr < end) {
    uint64_t b[3];

    if (addr != (unsigned long)addr || mrun_vm_query(0, (unsigned long)addr, b) != 0 || b[0] > addr ||
        !(b[2] & (unsigned)prot))
      return 0;
    addr = b[1];
  }
  return 1;
}

int mach_vm_read_overwrite(port_t task, mach_vm_address_t addr, mach_vm_size_t size, mach_vm_address_t data,
                           mach_vm_size_t* out_size) {
  if (task != mach_task_self_)
    return KERN_INVALID_ARGUMENT;
  if (!mrun_vm_accessible(addr, size, 1) || !mrun_vm_accessible(data, size, 2))
    return KERN_INVALID_ADDRESS;
  memmove((void*)(uintptr_t)data, (const void*)(uintptr_t)addr, (size_t)size);
  *out_size = size;
  return KERN_OK;
}

int mach_vm_write(port_t task, mach_vm_address_t addr, uintptr_t data, unsigned size) {
  if (task != mach_task_self_)
    return KERN_INVALID_ARGUMENT;
  if (!mrun_vm_accessible(addr, size, 2) || !mrun_vm_accessible(data, size, 1))
    return KERN_INVALID_ADDRESS;
  memmove((void*)(uintptr_t)addr, (const void*)data, size);
  return KERN_OK;
}

/* Suspending the own task would stop its only way to resume it. */
int task_suspend(port_t task) {
  (void)task;
  return KERN_FAILURE;
}

int task_resume(port_t task) {
  (void)task;
  return KERN_FAILURE;
}
