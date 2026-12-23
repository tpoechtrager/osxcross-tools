/* mprotect, the prot of mmap, MAP_FIXED, the errors of mmap, munmap, mprotect and msync (with the page size of
   the program: 16 KB on arm64), mlock, minherit, vm_protect and the mach_vm functions. Code written into a page
   and made executable runs. */
#include <errno.h>
#include <mach/mach.h>
#include <ptrauth.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

/* <mach/mach_vm.h> of the iOS SDKs is an #error; these are the declarations of the macOS SDK. */
kern_return_t mach_vm_allocate(vm_map_t, mach_vm_address_t*, mach_vm_size_t, int);
kern_return_t mach_vm_deallocate(vm_map_t, mach_vm_address_t, mach_vm_size_t);
kern_return_t mach_vm_protect(vm_map_t, mach_vm_address_t, mach_vm_size_t, boolean_t, vm_prot_t);

static int errors;

static void check(int ok, const char* what) {
  if (!ok) {
    fprintf(stderr, "mem-protect: %s (errno %d)\n", what, errno);
    errors++;
  }
}

static int fails(int r, int e) {
  return r == -1 && errno == e;
}

/* A function that returns 42, as machine code. */
static size_t code42(unsigned char* p) {
#if defined(__x86_64__)
  static const unsigned char c[] = {0xb8, 0x2a, 0, 0, 0, 0xc3}; /* mov eax, 42; ret */
#elif defined(__aarch64__)
  static const unsigned c[] = {0x52800540, 0xd65f03c0}; /* mov w0, #42; ret */
#else
  static const unsigned c[] = {0xe3a0002a, 0xe12fff1e}; /* ARM: mov r0, #42; bx lr */
#endif
  memcpy(p, c, sizeof c);
  return sizeof c;
}

int main(void) {
  size_t pg = (size_t)getpagesize();
  unsigned char *p, *q;

#if defined(__arm64__)
  check(pg == 16384, "page size");
#else
  check(pg == 4096, "page size");
#endif
  p = mmap(0, 4 * pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  if (p == MAP_FAILED)
    return 2;
  memset(p, 0x11, 4 * pg);
  check(mprotect(p + pg, pg, PROT_READ) == 0, "mprotect read-only");
  check(p[pg] == 0x11 && p[pg + pg - 1] == 0x11, "read-only page reads");
  check(mprotect(p + pg, pg, PROT_NONE) == 0 && mprotect(p + pg, pg, PROT_READ | PROT_WRITE) == 0, "mprotect back");
  p[pg] = 0x22;
  check(p[pg] == 0x22, "write after mprotect");
  check(fails(mprotect(p + 1, pg, PROT_READ), EINVAL), "mprotect of an unaligned address is EINVAL");
  check(pg == 4096 || fails(mprotect(p + 4096, 4096, PROT_READ), EINVAL), "mprotect inside a 16 KB page is EINVAL");
  check(fails(mprotect(p + 5 * pg, pg, PROT_READ), ENOMEM), "mprotect of unmapped memory is ENOMEM");
  check(mprotect(p, pg, PROT_READ) == 0 && mprotect(p, 2 * pg, PROT_READ | PROT_WRITE) == 0, "mprotect of two parts");
  check(mprotect(p + 1 * pg, 0, PROT_NONE) == 0, "mprotect of 0 bytes");

  /* MAP_FIXED inside a reservation, and over memory that has data. */
  q = mmap(p + pg, pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
  check(q == p + pg, "MAP_FIXED returns the address");
  check(q[0] == 0 && q[pg - 1] == 0 && p[0] == 0x11 && p[2 * pg] == 0x11, "MAP_FIXED replaces one page");
  q = mmap(0, 8 * pg, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
  check(q != MAP_FAILED, "reservation");
  check(mmap(q + 2 * pg, 3 * pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) == q + 2 * pg,
        "MAP_FIXED in a PROT_NONE reservation");
  memset(q + 2 * pg, 0x33, 3 * pg);
  check(munmap(q, 8 * pg) == 0, "munmap of the reservation");
  check(fails(mlock(q + 2 * pg, pg), ENOMEM), "the reservation is gone");

  /* The errors of mmap and munmap. */
  check(mmap(0, 0, PROT_READ, MAP_PRIVATE | MAP_ANON, -1, 0) == MAP_FAILED && errno == EINVAL, "mmap of 0 bytes");
  check(mmap(0, pg, PROT_READ, MAP_ANON, -1, 0) == MAP_FAILED && errno == EINVAL, "mmap without MAP_PRIVATE");
  check(mmap(p + 1, pg, PROT_READ, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) == MAP_FAILED && errno == EINVAL,
        "unaligned MAP_FIXED");
  check(mmap(0, pg, PROT_READ, MAP_PRIVATE, 999, 0) == MAP_FAILED && errno == EBADF, "mmap of a bad descriptor");
  check(fails(munmap(p + 1, pg), EINVAL), "unaligned munmap");

  /* msync, mlock, munlock, minherit. */
  check(msync(p, pg, MS_SYNC) == 0, "msync of anonymous memory");
  check(fails(msync(p + 1, pg, MS_SYNC), EINVAL), "unaligned msync");
  check(fails(msync(p, pg, MS_SYNC | MS_ASYNC), EINVAL), "msync with MS_SYNC and MS_ASYNC");
  check(fails(msync(p + 5 * pg, pg, MS_SYNC), ENOMEM), "msync of unmapped memory");
  check(mlock(p + 1, 2 * pg) == 0 && munlock(p + 1, 2 * pg) == 0, "mlock and munlock");
  check(minherit(p, pg, VM_INHERIT_NONE) == 0, "minherit");
  check(fails(minherit(p, pg, 7), EINVAL), "minherit with a bad value");

  /* Code: written into a page, made executable, called. RWX is allowed. */
  for (int i = 0; i < 2; i++) {
    unsigned char* c = mmap(0, pg, i ? PROT_READ | PROT_WRITE | PROT_EXEC : PROT_READ | PROT_WRITE,
                            MAP_PRIVATE | MAP_ANON, -1, 0);
    size_t n;
    int (*f)(void);

    check(c != MAP_FAILED, i ? "mmap RWX" : "mmap RW");
    if (c == MAP_FAILED)
      continue;
    n = code42(c);
    check(i || mprotect(c, pg, PROT_READ | PROT_EXEC) == 0, "mprotect RX");
    __builtin___clear_cache((char*)c, (char*)c + n);
    f = (int (*)(void))ptrauth_sign_unauthenticated((void*)c, ptrauth_key_asia, 0);
    check(f() == 42, i ? "code in an RWX page" : "code in an RX page");
    munmap(c, pg);
  }

  /* Mach: vm_protect, mach_vm_allocate, mach_vm_protect, mach_vm_deallocate; vm_deallocate of mmap memory. */
  {
    vm_address_t a = 0;
    mach_vm_address_t b = 0;

    check(vm_allocate(mach_task_self(), &a, 2 * pg, VM_FLAGS_ANYWHERE) == KERN_SUCCESS, "vm_allocate");
    check(vm_protect(mach_task_self(), a, pg, 0, VM_PROT_READ) == KERN_SUCCESS, "vm_protect");
    check(vm_protect(mach_task_self(), a + 64 * pg, pg, 0, VM_PROT_READ) == KERN_INVALID_ADDRESS,
          "vm_protect of unmapped memory");
    check(munmap((void*)a, 2 * pg) == 0 && fails(mlock((void*)a, pg), ENOMEM), "munmap of vm_allocate memory");
    check(mach_vm_allocate(mach_task_self(), &b, pg, VM_FLAGS_ANYWHERE) == KERN_SUCCESS && b, "mach_vm_allocate");
    *(volatile int*)(uintptr_t)b = 1;
    check(mach_vm_protect(mach_task_self(), b, pg, 0, VM_PROT_READ) == KERN_SUCCESS, "mach_vm_protect");
    check(mach_vm_deallocate(mach_task_self(), b, pg) == KERN_SUCCESS, "mach_vm_deallocate");
    check(vm_deallocate(mach_task_self(), (vm_address_t)p, 4 * pg) == KERN_SUCCESS && fails(mlock(p, pg), ENOMEM),
          "vm_deallocate of mmap memory");
  }

  if (errors)
    return 1;
  puts("mem-protect ok");
  return 0;
}
