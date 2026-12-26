//--- mach-vm-map.c
/* mach_vm_map and mach_vm_remap: anonymous memory anywhere, with a mask, at an address, over a mapping; a second
   address for the same pages, and a copy of them. The expected output is what macOS 27 prints. */
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <ptrauth.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef int fn(void);

int main(void) {
  mach_port_t self = mach_task_self();
  mach_vm_size_t page = (mach_vm_size_t)getpagesize(), size = 4 * page;
  mach_vm_address_t a = 0, b = 0, c, hole;
  vm_prot_t cur = 0, max = 0;
  kern_return_t r;

  r = mach_vm_map(self, &a, size, 0, VM_FLAGS_ANYWHERE, MEMORY_OBJECT_NULL, 0, FALSE, VM_PROT_DEFAULT, VM_PROT_ALL, VM_INHERIT_DEFAULT);
  printf("anywhere: %d aligned %d zero %d\n", r, a % page == 0, *(char*)a == 0);
  r = mach_vm_map(self, &b, size, 0x1ffffff, VM_FLAGS_ANYWHERE, MEMORY_OBJECT_NULL, 0, FALSE, VM_PROT_READ, VM_PROT_ALL, VM_INHERIT_DEFAULT);
  printf("mask of 32 MB: %d aligned %d\n", r, (b & 0x1ffffff) == 0);
  mach_vm_deallocate(self, b, size);

  strcpy((char*)a, "text");
  c = a;
  r = mach_vm_map(self, &c, page, 0, VM_FLAGS_FIXED, MEMORY_OBJECT_NULL, 0, FALSE, VM_PROT_DEFAULT, VM_PROT_ALL, VM_INHERIT_DEFAULT);
  printf("fixed over a mapping: %d, kept %d\n", r, strcmp((char*)a, "text") == 0);
  c = a;
  r = mach_vm_map(self, &c, page, 0, VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE, MEMORY_OBJECT_NULL, 0, FALSE, VM_PROT_DEFAULT, VM_PROT_ALL,
                  VM_INHERIT_DEFAULT);
  printf("with overwrite: %d, zero %d\n", r, *(char*)a == 0);
  mach_vm_deallocate(self, a + page, page);
  c = a + page;
  r = mach_vm_map(self, &c, page, 0, VM_FLAGS_FIXED, MEMORY_OBJECT_NULL, 0, FALSE, VM_PROT_DEFAULT, VM_PROT_ALL, VM_INHERIT_DEFAULT);
  printf("fixed in a hole: %d %d\n", r, c == a + page);
  c = 0;
  r = mach_vm_map(self, &c, 0, 0, VM_FLAGS_ANYWHERE, MEMORY_OBJECT_NULL, 0, FALSE, VM_PROT_DEFAULT, VM_PROT_ALL, VM_INHERIT_DEFAULT);
  printf("size 0: %d\n", r);

  /* Shared pages, or KERN_NOT_SUPPORTED: never a copy that looks like shared pages. */
  strcpy((char*)a, "first");
  b = 0;
  r = mach_vm_remap(self, &b, size, 0, VM_FLAGS_ANYWHERE, self, a, FALSE, &cur, &max, VM_INHERIT_SHARE);
  if (!r)
    strcpy((char*)b, "second");
  printf("shared: %d\n", r ? r == KERN_NOT_SUPPORTED : strcmp((char*)a, "second") == 0);
  if (!r)
    mach_vm_deallocate(self, b, size);
  b = a;
  strcpy((char*)b, "second");

  c = 0;
  r = mach_vm_remap(self, &c, size, 0, VM_FLAGS_ANYWHERE, self, b, TRUE, &cur, &max, VM_INHERIT_COPY);
  printf("copy: %d cur %d max %d text %s\n", r, cur, max, r ? "-" : (char*)c);
  if (!r) {
    strcpy((char*)c, "own");
    printf("source of the copy: %s\n", (char*)b);
  }

  /* Over a reservation, as allocators and JIT compilers do it. */
  hole = (mach_vm_address_t)mmap(0, 4 * size, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
  a = hole + size;
  r = mach_vm_remap(self, &a, size, 0, VM_FLAGS_FIXED, self, b, TRUE, &cur, &max, VM_INHERIT_COPY);
  printf("fixed over a mapping: %d\n", r);
  a = hole + size;
  r = mach_vm_remap(self, &a, size, 0, VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE, self, b, TRUE, &cur, &max, VM_INHERIT_COPY);
  printf("with overwrite: %d %d text %s\n", r, a == hole + size, r ? "-" : (char*)a);

  /* A source with a hole, and the code of the program at a second address. */
  mach_vm_deallocate(self, c + page, page);
  a = 0;
  r = mach_vm_remap(self, &a, size, 0, VM_FLAGS_ANYWHERE, self, c, FALSE, &cur, &max, VM_INHERIT_SHARE);
  printf("source with a hole: %d\n", r);
  /* On arm64e, a function pointer carries a signature, which is no part of the address. */
  c = (mach_vm_address_t)(uintptr_t)ptrauth_strip((void*)main, ptrauth_key_asia) & ~(page - 1);
  a = 0;
  r = mach_vm_remap(self, &a, page, 0, VM_FLAGS_ANYWHERE, self, c, FALSE, &cur, &max, VM_INHERIT_SHARE);
  printf("code: %d cur %d same %d\n", r, cur, !r && memcmp((void*)a, (void*)c, page) == 0);
  return 0;
}
//--- mach-vm-map.expected
anywhere: 0 aligned 1 zero 1
mask of 32 MB: 0 aligned 1
fixed over a mapping: 3, kept 1
with overwrite: 0, zero 1
fixed in a hole: 0 1
size 0: 4
shared: 1
copy: 0 cur 3 max 7 text second
source of the copy: second
fixed over a mapping: 3
with overwrite: 0 1 text second
source with a hole: 1
code: 0 cur 5 same 1
