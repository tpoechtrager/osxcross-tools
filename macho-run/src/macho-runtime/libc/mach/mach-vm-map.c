/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* vm_copy, vm_map, mach_vm_map, mach_vm_remap and mach_make_memory_entry. The emulator has one task and no memory
   objects: vm_map allocates anonymous memory only, and the memory entry calls fail with KERN_NOT_SUPPORTED (on macOS they
   succeed). Two addresses cannot share their pages: mach_vm_remap copies them, and fails with KERN_NOT_SUPPORTED where a
   later write to one of them would have to show in the other. */
#include <mach/mach.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#ifndef VM_FLAGS_OVERWRITE /* not in the iOS 4.2 SDK */
#define VM_FLAGS_OVERWRITE 0x4000
#endif

extern int mrun_vm_accessible(uint64_t addr, uint64_t size, int prot); /* mach-vm-region.c */
extern long mrun_vm_query(long what, unsigned long addr, uint64_t* block);

kern_return_t vm_copy(vm_map_t task, vm_address_t source, vm_size_t size, vm_address_t dest) {
  if (task != mach_task_self())
    return MACH_SEND_INVALID_DEST;
  if (!size)
    return KERN_SUCCESS;
  if (!mrun_vm_accessible(source, size, VM_PROT_READ) || !mrun_vm_accessible(dest, size, VM_PROT_WRITE))
    return KERN_INVALID_ADDRESS;
  memmove((void*)dest, (const void*)source, size);
  return KERN_SUCCESS;
}

/* The end of the mapped range at A, and the protection that all its mappings up to END have. A hole: 0. */
static uint64_t mapped_to(uint64_t a, uint64_t end, int* all, int* any) {
  uint64_t region[3];

  for (*all = VM_PROT_ALL, *any = 0; a < end; a = region[1]) {
    if (mrun_vm_query(0, (unsigned long)a, region) != 0 || region[0] > a)
      return 0;
    *all &= (int)region[2];
    *any |= (int)region[2];
  }

  return a;
}

/* LEN bytes of zeros at *ADDRESS or, with VM_FLAGS_ANYWHERE, at an address without the bits of MASK. */
static kern_return_t place(vm_address_t* address, vm_size_t len, vm_address_t mask, int flags) {
  vm_address_t page = (vm_address_t)getpagesize(), a, raw;

  if (flags & VM_FLAGS_ANYWHERE) {
    vm_size_t extra;

    mask = mask & ~(page - 1);
    extra = mask ? (mask | (page - 1)) + 1 - page : 0; /* mmap already returns a page */
    if (len + extra < len)
      return KERN_NO_SPACE;
    /* Not vm_allocate: its area in the loader has 128 MB. */
    raw = (vm_address_t)mmap(NULL, len + extra, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (raw == (vm_address_t)MAP_FAILED)
      return KERN_NO_SPACE;
    a = (raw + mask) & ~mask;
    if (a != raw)
      vm_deallocate(mach_task_self(), raw, a - raw);
    if (a + len != raw + len + extra)
      vm_deallocate(mach_task_self(), a + len, raw + extra - a);
  } else {
    uint64_t region[3];

    /* MAP_FIXED would replace what is mapped there (the loader takes no hint without it). */
    a = *address & ~(page - 1);
    if ((!(flags & VM_FLAGS_OVERWRITE) && mrun_vm_query(0, a, region) == 0 && region[0] < (uint64_t)a + len) ||
        mmap((void*)a, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) != (void*)a)
      return KERN_NO_SPACE;
  }

  *address = a;
  return KERN_SUCCESS;
}

kern_return_t vm_map(vm_map_t task, vm_address_t* address, vm_size_t size, vm_address_t mask, int flags,
                     mem_entry_name_port_t object, vm_offset_t offset, boolean_t copy, vm_prot_t cur,
                     vm_prot_t max, vm_inherit_t inheritance) {
  vm_address_t page = (vm_address_t)getpagesize(), len = (size + page - 1) & ~(page - 1);
  kern_return_t r;

  (void)offset;
  (void)copy;
  if (task != mach_task_self())
    return MACH_SEND_INVALID_DEST;
  if (object != MACH_PORT_NULL)
    return MACH_SEND_INVALID_RIGHT;
  if (!size || len < size || (cur & ~VM_PROT_ALL) || (max & ~VM_PROT_ALL) || inheritance > VM_INHERIT_NONE)
    return KERN_INVALID_ARGUMENT;

  r = place(address, len, mask, flags);
  if (r == KERN_SUCCESS && cur != VM_PROT_DEFAULT)
    vm_protect(task, *address, len, FALSE, cur);
  return r;
}

#ifdef __LP64__
kern_return_t mach_vm_map(vm_map_t task, uint64_t* address, uint64_t size, uint64_t mask, int flags,
                          mem_entry_name_port_t object, uint64_t offset, boolean_t copy, vm_prot_t cur, vm_prot_t max,
                          vm_inherit_t inheritance) {
  vm_address_t a = (vm_address_t)*address;
  kern_return_t r = vm_map(task, &a, size, mask, flags, object, offset, copy, cur, max, inheritance);

  if (r == KERN_SUCCESS)
    *address = a;
  return r;
}

kern_return_t mach_vm_remap(vm_map_t task, uint64_t* target, uint64_t size, uint64_t mask, int flags, vm_map_t from,
                            uint64_t source, boolean_t copy, vm_prot_t* cur, vm_prot_t* max, vm_inherit_t inheritance) {
  uint64_t page = (uint64_t)getpagesize(), first = source & ~(page - 1), len = ((source + size + page - 1) & ~(page - 1)) - first;
  vm_address_t a = (vm_address_t)*target;
  int all, any;
  kern_return_t r;

  if (task != mach_task_self() || from != mach_task_self())
    return MACH_SEND_INVALID_DEST;
  if (!size || first + len < first || inheritance > VM_INHERIT_NONE)
    return KERN_INVALID_ARGUMENT;
  if (!mapped_to(first, first + len, &all, &any))
    return KERN_INVALID_ADDRESS;
  if (!copy && (any & VM_PROT_WRITE))
    return KERN_NOT_SUPPORTED;
  if (!(all & VM_PROT_READ))
    return KERN_PROTECTION_FAILURE;

  r = place(&a, len, mask, flags);
  if (r != KERN_SUCCESS)
    return r;
  memcpy((void*)a, (const void*)first, len);
  if (all != VM_PROT_DEFAULT)
    vm_protect(task, a, len, FALSE, all);
  *target = a;
  *cur = all;
  *max = VM_PROT_ALL;
  return KERN_SUCCESS;
}
#endif

static kern_return_t no_memory_entry(vm_map_t task) {
  return task != mach_task_self() ? MACH_SEND_INVALID_DEST : KERN_NOT_SUPPORTED;
}

kern_return_t mach_make_memory_entry_64(vm_map_t task, memory_object_size_t* size, memory_object_offset_t offset,
                                        vm_prot_t permission, mach_port_t* object, mem_entry_name_port_t parent) {
  (void)size;
  (void)offset;
  (void)permission;
  (void)object;
  (void)parent;
  return no_memory_entry(task);
}

kern_return_t mach_make_memory_entry(vm_map_t task, vm_size_t* size, vm_offset_t offset, vm_prot_t permission,
                                     mem_entry_name_port_t* object, mem_entry_name_port_t parent) {
  (void)size;
  (void)offset;
  (void)permission;
  (void)object;
  (void)parent;
  return no_memory_entry(task);
}
