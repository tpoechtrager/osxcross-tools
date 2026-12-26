//--- mmap-reserve.c
// The mappings of ThreadSanitizer at fixed addresses: shadow memory of 40 TB, and most of the other addresses taken
// without access, where Linux has the vdso at a random address. Then the memory of a part of such a range. The expected
// output, mmap-reserve.expected, is from macOS 27.3 (arm64).
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#include <errno.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define TB (1ull << 40)
#ifdef __arm64__
#define PAGE 16384
#else
#define PAGE 4096
#endif

static int map(const char *what, unsigned long long start, unsigned long long end, int prot) {
  void *p = mmap((void *)start, end - start, prot, MAP_PRIVATE | MAP_ANON | MAP_FIXED | MAP_NORESERVE, -1, 0);
  printf("%s: %s\n", what, p == (void *)start ? "mapped" : strerror(errno));
  return p != (void *)start;
}

static void protection(const char *what, void *p) {
  mach_vm_address_t a = (mach_vm_address_t)p;
  mach_vm_size_t size;
  vm_region_basic_info_data_64_t info;
  mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
  mach_port_t object;
  kern_return_t e = mach_vm_region(mach_task_self(), &a, &size, VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &count,
                                   &object);
  printf("%s: %d, listed %d, protection %d\n", what, e, a <= (mach_vm_address_t)p, info.protection);
}

int main(void) {
  int failed = map("shadow", 0x100000000000, 0x300000000000, PROT_READ | PROT_WRITE);
  failed += map("meta shadow", 0x300000000000, 0x380000000000, PROT_READ | PROT_WRITE);
  failed += map("gap", 0x380000000000, 0x550000000000, PROT_NONE);
  failed += map("upper gap", 0x5a0000000000, 0x7f0000000000, PROT_NONE);
  if (failed)
    return 1;

  *(int *)0x200000000000 = 1;

  // Access to a few pages in the middle.
  char *p = (char *)0x600000000000;
  protection("reserved", p);
  printf("mprotect %d\n", mprotect(p, 4 * PAGE, PROT_READ | PROT_WRITE));
  protection("in use", p);
  protection("behind it", p + 4 * PAGE);
  printf("zero %d\n", p[0] | p[4 * PAGE - 1]);
  strcpy(p + PAGE - 3, "across two pages");

  // A system call writes there.
  int fds[2];
  pipe(fds);
  write(fds[1], "from a pipe", 12);
  printf("read %zd\n", read(fds[0], p + 2 * PAGE - 5, 12));
  printf("%s, %s\n", p + PAGE - 3, p + 2 * PAGE - 5);

  // The pages keep their contents without access, and neighbours join them.
  mprotect(p, 4 * PAGE, PROT_NONE);
  printf("mprotect %d\n", mprotect(p - PAGE, 6 * PAGE, PROT_READ | PROT_WRITE));
  printf("%s, %d\n", p + PAGE - 3, p[-1] | p[5 * PAGE - 1]);

  // Another mapping over a part, and a hole.
  char *q = p + TB;
  void *m = mmap(q, 2 * PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
  printf("over a part %d\n", m == q);
  strcpy(q, "part");
  printf("munmap %d\n", munmap(q + PAGE, PAGE));
  protection("before the part", q - PAGE);
  printf("mprotect of the hole: %d\n", mprotect(q + PAGE, PAGE, PROT_READ));

  // The children have copies.
  fflush(stdout);
  pid_t child = fork();
  if (!child) {
    printf("child: %s, %s, %d\n", p + PAGE - 3, q, *(int *)0x200000000000);
    p[PAGE - 3] = 'A';
    *(int *)0x200000000000 = 2;
    char *r = p + 2 * TB;
    printf("child: mprotect %d\n", mprotect(r, PAGE, PROT_READ | PROT_WRITE));
    r[0] = 1;
    protection("child: behind it", r + PAGE);
    fflush(stdout);
    _exit(0);
  }
  int status = -1;
  waitpid(child, &status, 0);
  printf("status %d, parent: %s, %d\n", status, p + PAGE - 3, *(int *)0x200000000000);

  // macho-run makes the changes of a vfork child in the parent, macOS 27.3 copies the process.
  child = vfork();
  if (!child) {
    char *r = p + 3 * TB;
    int ok = mprotect(r, PAGE, PROT_READ | PROT_WRITE) == 0;
    r[0] = 'v';
    ok = ok && mmap(p + 4 * TB, 2 * TB, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) == p + 4 * TB;
    ok = ok && mprotect(p + 5 * TB, PAGE, PROT_READ | PROT_WRITE) == 0;
    p[5 * TB] = 'w';
    _exit(ok ? 3 : 4);
  }
  waitpid(child, &status, 0);
  printf("vfork: status %d\n", WEXITSTATUS(status));

  // Nothing maps into a reserved range by itself, and an access is a fault.
  p = mmap(0, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  printf("elsewhere %d\n", p != MAP_FAILED && ((unsigned long long)p < 0x5a0000000000 || (unsigned long long)p >= 0x7f0000000000));
  child = fork();
  if (!child) {
    *(volatile char *)0x500000000000 = 1;
    _exit(0);
  }
  waitpid(child, &status, 0);
  printf("signal %d\n", WTERMSIG(status));
  return 0;
}
//--- mmap-reserve.expected
shadow: mapped
meta shadow: mapped
gap: mapped
upper gap: mapped
reserved: 0, listed 1, protection 0
mprotect 0
in use: 0, listed 1, protection 3
behind it: 0, listed 1, protection 0
zero 0
read 12
across two pages, from a pipe
mprotect 0
across two pages, 0
over a part 1
munmap 0
before the part: 0, listed 1, protection 0
mprotect of the hole: -1
child: across two pages, part, 1
child: mprotect 0
child: behind it: 0, listed 1, protection 0
status 0, parent: across two pages, 1
vfork: status 3
elsewhere 1
signal 10
