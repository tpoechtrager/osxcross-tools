/* vm_copy, vm_map and mach_make_memory_entry. The emulator has one task and no memory objects: vm_map allocates
   anonymous memory only, and the memory entry calls fail with KERN_NOT_SUPPORTED (on macOS they succeed). */
#include <mach/mach.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

extern int emu_vm_accessible(uint64_t addr, uint64_t size, int prot); /* mach-vm-region.c */
extern long emu_vm_query(long what, unsigned long addr, uint64_t* block);

kern_return_t vm_copy(vm_map_t task, vm_address_t source, vm_size_t size, vm_address_t dest) {
  if (task != mach_task_self())
    return MACH_SEND_INVALID_DEST;
  if (!size)
    return KERN_SUCCESS;
  if (!emu_vm_accessible(source, size, VM_PROT_READ) || !emu_vm_accessible(dest, size, VM_PROT_WRITE))
    return KERN_INVALID_ADDRESS;
  memmove((void*)dest, (const void*)source, size);
  return KERN_SUCCESS;
}

kern_return_t vm_map(vm_map_t task, vm_address_t* address, vm_size_t size, vm_address_t mask, int flags,
                     mem_entry_name_port_t object, vm_offset_t offset, boolean_t copy, vm_prot_t cur,
                     vm_prot_t max, vm_inherit_t inheritance) {
  vm_address_t page = (vm_address_t)getpagesize(), len = (size + page - 1) & ~(page - 1), a, raw;

  (void)offset;
  (void)copy;
  if (task != mach_task_self())
    return MACH_SEND_INVALID_DEST;
  if (object != MACH_PORT_NULL)
    return MACH_SEND_INVALID_RIGHT;
  if (!size || len < size || (cur & ~VM_PROT_ALL) || (max & ~VM_PROT_ALL) || inheritance > VM_INHERIT_NONE)
    return KERN_INVALID_ARGUMENT;

  if (flags & VM_FLAGS_ANYWHERE) {
    vm_size_t extra;

    mask = mask & ~(page - 1);
    extra = mask ? (mask | (page - 1)) + 1 - page : 0; /* mmap already returns a page */
    if (len + extra < len || vm_allocate(task, &raw, len + extra, VM_FLAGS_ANYWHERE) != KERN_SUCCESS)
      return KERN_NO_SPACE;
    a = (raw + mask) & ~mask;
    if (a != raw)
      vm_deallocate(task, raw, a - raw);
    if (a + len != raw + len + extra)
      vm_deallocate(task, a + len, raw + extra - a);
  } else {
    uint64_t region[3];

    /* MAP_FIXED would replace what is mapped there (the loader takes no hint without it). */
    a = *address & ~(page - 1);
    if ((emu_vm_query(0, a, region) == 0 && region[0] < (uint64_t)a + len) ||
        mmap((void*)a, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) != (void*)a)
      return KERN_NO_SPACE;
  }

  if (cur != VM_PROT_DEFAULT)
    vm_protect(task, a, len, FALSE, cur);
  *address = a;
  return KERN_SUCCESS;
}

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
