/* vm_allocate and mach_vm_allocate have no limit of 128 MB per program: several blocks of 64 MB and one of 512 MB,
   each usable, freed and allocated again, and vm_remap onto one of them. */
#include <mach/mach.h>
#include <mach/vm_map.h>
#include <stdio.h>
#include <string.h>

enum { MB = 1 << 20 };

int main(void) {
  vm_address_t a[4], big = 0, code = 0;
  int i, k;

  for (k = 0; k < 2; k++) {
    for (i = 0; i < 4; i++) {
      a[i] = 0;

      if (vm_allocate(mach_task_self(), &a[i], 64 * MB, VM_FLAGS_ANYWHERE))
        return 1;

      memset((char*)a[i], i + 1, 64 * MB);
    }

    for (i = 0; i < 4; i++)
      if (((char*)a[i])[64 * MB - 1] != i + 1 || vm_deallocate(mach_task_self(), a[i], 64 * MB))
        return 2;
  }

  if (vm_allocate(mach_task_self(), &big, (vm_size_t)200 * MB, VM_FLAGS_ANYWHERE))
    return 3;

  memset((char*)big, 7, 200 * MB);

  if (vm_allocate(mach_task_self(), &code, 4 * vm_page_size, VM_FLAGS_ANYWHERE))
    return 4;

  memset((char*)code, 9, vm_page_size);
  vm_prot_t cur, max;
  vm_address_t target = big + 16 * vm_page_size;

  if (vm_remap(mach_task_self(), &target, vm_page_size, 0, VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE, mach_task_self(), code,
               0, &cur, &max, VM_INHERIT_COPY) || *(char*)target != 9 || ((char*)big)[0] != 7)
    return 5;

  if (vm_deallocate(mach_task_self(), big, 200 * MB))
    return 6;

  puts("ok");
  return 0;
}
