/* Mappings, their protection and residency, shared memory and the sizes of the stacks. */
//--- mincore.c
/* mincore reports the pages that the program has written as resident (macOS reports pages that were never touched as
   not resident, the emulator reports all as resident: not compared), also for an address that is not page aligned,
   and mlock and munlock succeed (checked against macOS 26). */
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

int main(void)
{
  size_t pg = (size_t)getpagesize();
  char* p = mmap(0, 4 * pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  char vec[8] = {0};

  if (p != MAP_FAILED)
    memset(p, 1, 4 * pg);
  if (p == MAP_FAILED || mincore(p, 4 * pg, vec) != 0)
    return 1;
  for (int i = 0; i < 4; i++)
    if (!(vec[i] & 1))
      return 2;
  if (mincore(p + 1, pg, vec) != 0 || !(vec[0] & 1) || !(vec[1] & 1)) /* the range touches two pages */
    return 3;
  if (mlock(p, pg) != 0 || munlock(p, pg) != 0)
    return 4;
  puts("mincore ok");
  return 0;
}
//--- mincore-pages.c
// mincore: one byte per page and no error for any range, as Darwin. The expected output, mincore-pages.expected, is from
// macOS 26. A page that was only read has another value there (0x83) than the loader reports, so the program writes
// the pages it touches.
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static void show(const char* what, int r, const char* v, int n)
{
  printf("%s: %d errno %d:", what, r, r ? errno : 0);

  for (int i = 0; i < n; i++)
    printf(" %#x", (unsigned char)v[i]);

  printf("\n");
}

int main(void)
{
  long ps = getpagesize();
  char v[16];
  char* m = mmap(0, 8 * ps, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);

  memset(v, 0x55, sizeof v);
  show("untouched", mincore(m, 8 * ps, v), v, 8);
  m[ps] = 1;
  m[3 * ps] = 1;
  memset(v, 0x55, sizeof v);
  show("two pages written", mincore(m, 8 * ps, v), v, 8);
  memset(v, 0x55, sizeof v);
  show("unaligned address", mincore(m + 1, ps, v), v, 2);
  munmap(m + 6 * ps, ps);
  memset(v, 0x55, sizeof v);
  show("hole", mincore(m + 5 * ps, 3 * ps, v), v, 3);
  memset(v, 0x55, sizeof v);
  show("length 0", mincore(m, 0, v), v, 1);
  memset(v, 0x55, sizeof v);
  show("address not mapped", mincore((void*)(ps * 16), ps, v), v, 1);
  return 0;
}
//--- mincore-pages.expected
untouched: 0 errno 0: 0x80 0x80 0x80 0x80 0x80 0x80 0x80 0x80
two pages written: 0 errno 0: 0x80 0x87 0x80 0x87 0x80 0x80 0x80 0x80
unaligned address: 0 errno 0: 0x80 0x87
hole: 0 errno 0: 0x80 0x80 0x80
length 0: 0 errno 0: 0x55
address not mapped: 0 errno 0: 0x80
//--- mmap-fixed-replace.c
// MAP_FIXED replaces what is mapped there. The loader hands out mmap addresses from 64 GB to 252 GB; the ranges here lie
// at both ends of that area and reach out of it, and the one at the start covers the first mapping, the C library's heap
// chunk. The program prints with write and ends with _exit, because the C library's data is gone then. The expected
// output, mmap-fixed-replace.expected, is from macOS 26.
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static void say(const char* s)
{
  write(1, s, strlen(s));
}

static void* fixed(uintptr_t addr, size_t len)
{
  return mmap((void*)addr, len, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE | MAP_FIXED, -1, 0);
}

static void region(const char* name, uintptr_t base, size_t len)
{
  char* a = (char*)fixed(base, len);
  int ok = (uintptr_t)a == base;

  say(name);
  say(ok ? ": mapped at the address\n" : ": FAILED to map at the address\n");

  if (!ok)
    return;

  a[0] = 1;
  a[len / 2] = 2;
  a[len - 1] = 3;

  // Over the middle, then over everything again.
  char* b = (char*)fixed(base + len / 2 - 0x100000, 0x200000);

  say(name);
  say((uintptr_t)b == base + len / 2 - 0x100000 && a[0] == 1 && a[len - 1] == 3 && a[len / 2] == 0 ? ": middle replaced, the rest kept\n"
                                                                                                      : ": FAILED to replace the middle\n");
  b = (char*)fixed(base, len);
  say(name);
  say((uintptr_t)b == base && a[0] == 0 && a[len - 1] == 0 ? ": everything replaced\n" : ": FAILED to replace everything\n");
  munmap(a, len);
}

int main(void)
{
  region("up to 252 GB", 0x3eff000000ull, 0x2000000);
  region("from 64 GB", 0x0fff000000ull, 0x2000000);
  _exit(0);
}
//--- mmap-fixed-replace.expected
up to 252 GB: mapped at the address
up to 252 GB: middle replaced, the rest kept
up to 252 GB: everything replaced
from 64 GB: mapped at the address
from 64 GB: middle replaced, the rest kept
from 64 GB: everything replaced
//--- mem-huge.c
/* Sizes of 4 GB and more. A 32-bit macho-run has no room for them: mmap must fail then, not map the low 32 bits.
   read and write of more than INT_MAX bytes fail with EINVAL, as on macOS. */
#include <errno.h>
#include <sys/mman.h>
#include <unistd.h>

int main(void)
{
  const size_t n = (4ull << 30) + 0x4000;
  char *p = mmap(0, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  static char b[4];

  if (p == MAP_FAILED) {
    if (errno != ENOMEM) return 1;
  } else {
    p[0] = 1;
    p[n - 1] = 2;
    if (p[0] != 1 || p[n - 1] != 2) return 2;
  }
  if (read(0, b, 4ull << 30) != -1 || errno != EINVAL) return 3;
  if (write(1, b, (4ull << 30) + 4) != -1 || errno != EINVAL) return 4;
  return 0;
}
//--- mem-guard.c
/* An access that the protection of a page forbids faults (MODE=read, write, exec, none), and the program
   ends with the status of the fault. MODE=ok makes the same accesses where they are allowed. */
#include <ptrauth.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

int main(void) {
  const char* mode = getenv("MODE");
  size_t pg = (size_t)getpagesize();
  volatile unsigned char* p = mmap(0, 3 * pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);

  if (!mode || p == MAP_FAILED)
    return 2;
  p[pg] = 1;
  if (!strcmp(mode, "read") || !strcmp(mode, "write") || !strcmp(mode, "ok")) {
    /* A guard page in the middle: read-only for "write", inaccessible for "read". */
    if (mprotect((void*)(p + pg), pg, !strcmp(mode, "write") ? PROT_READ : !strcmp(mode, "ok") ? PROT_READ | PROT_WRITE : PROT_NONE))
      return 3;
    p[0] = p[2 * pg] = 4; /* the neighbors stay writable */
    if (!strcmp(mode, "write"))
      return p[pg] == 1 ? (p[pg + 8] = 5, 0) : 4;
    return p[pg + 8] == 0 ? 0 : 0;
  }
  if (!strcmp(mode, "none")) { /* PROT_NONE from mmap on */
    volatile unsigned char* q = mmap(0, pg, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    return q == MAP_FAILED ? 2 : q[1];
  }
  if (!strcmp(mode, "exec")) { /* a jump into a page without PROT_EXEC */
    void (*f)(void) = (void (*)(void))ptrauth_sign_unauthenticated((void*)(p + pg), ptrauth_key_asia, 0);
    f();
    return 0;
  }
  return 2;
}
//--- jit-write.c
// Code written into MAP_JIT memory between the write-protection switches of the JIT API runs, as GCC's heap
// trampolines for nested functions do it. macOS 26 on an Intel Mac prints the same lines (supported=0).
// The functions are declared here because the SDK marks some of them unavailable for iOS.
#include <ptrauth.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#ifndef MAP_JIT
#define MAP_JIT 0x800
#endif

extern void jit_protect(int) __asm__("_pthread_jit_write_protect_np");
extern int jit_supported(void) __asm__("_pthread_jit_write_protect_supported_np");
extern int jit_with_callback(int (*)(void*), void*) __asm__("_pthread_jit_write_with_callback_np");

static int add_one(void* ctx) {
  return *(int*)ctx + 1;
}

int main(void) {
#if defined(__x86_64__) || defined(__i386__)
  static const unsigned char code[] = {0xb8, 0x2a, 0, 0, 0, 0xc3}; // mov $42, %eax; ret
#else
  static const unsigned code[] = {0x52800540, 0xd65f03c0}; // mov w0, #42; ret
#endif
  int v = 41;
  void* p = mmap(0, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_ANON | MAP_PRIVATE | MAP_JIT, -1, 0);
  if (p == MAP_FAILED) return 1;
  printf("supported=%d\n", jit_supported());
  jit_protect(0);
  memcpy(p, code, sizeof code);
  jit_protect(1);
  __builtin___clear_cache((char*)p, (char*)p + sizeof code);
  int r = ((int (*)(void))ptrauth_sign_unauthenticated(p, ptrauth_key_asia, 0))();
  printf("call=%d\n", r);
  int c = jit_with_callback(add_one, &v);
  printf("callback=%d\n", c);
  return r == 42 && c == 42 ? 0 : 2;
}
//--- jit-write.expected
supported=0
call=42
callback=42
//--- shm-processes.c
/* A shared memory object by name in two processes: the child writes what the parent reads, and the parent's unlink
   removes the name for a program started later. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

static int n;
#define CHECK(c) do { n++; if (!(c)) { printf("check %d: errno %d\n", n, errno); return n; } } while (0)

static char* map(int fd) {
  return mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
}

int main(void) {
  char name[32];
  int st;

  snprintf(name, sizeof name, "/shmp%d/../x", (int)getpid());
  CHECK(shm_open(name, O_RDWR) == -1 && errno == ENOENT);
  pid_t pid = fork();
  if (pid == 0) {
    int fd = shm_open(name, O_CREAT | O_EXCL | O_RDWR, 0600);
    char* m;
    if (fd < 0 || ftruncate(fd, 4096) || (m = map(fd)) == MAP_FAILED)
      _exit(1);
    strcpy(m, "from the child");
    _exit(0);
  }
  CHECK(pid > 0 && waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);
  int fd = shm_open(name, O_RDWR);
  CHECK(fd >= 0);
  char* m = map(fd);
  CHECK(m != MAP_FAILED);
  printf("parent reads %s\n", m);
  CHECK(shm_unlink(name) == 0);
  CHECK(shm_unlink(name) == -1 && errno == ENOENT);
  CHECK(shm_open(name, O_RDWR) == -1 && errno == ENOENT);
  return 0;
}
//--- shm-processes.expected
parent reads from the child
//--- stack-min.c
// pthread_attr_setstacksize takes PTHREAD_STACK_MIN (8 KiB on x86, 16 KiB on ARM) and nothing below it. The exit
// code is the number of the first check that fails.
#include <errno.h>
#include <limits.h>
#include <pthread.h>

static void* thread(void* a) {
  return a;
}

int main(void) {
  pthread_attr_t a;
  pthread_t t;
  void* r = 0;

  if (pthread_attr_init(&a) || pthread_attr_setstacksize(&a, PTHREAD_STACK_MIN - 4096) != EINVAL)
    return 1;
  if (pthread_attr_setstacksize(&a, PTHREAD_STACK_MIN) != 0)
    return 2;
  if (pthread_create(&t, &a, thread, &a) || pthread_join(t, &r) || r != &a)
    return 3;
  return 0;
}
//--- stack-sizes.c
// The stack of the main thread and the default stack of a new thread. The expected output, stack-sizes.expected, is
// from macOS 26.
#include <pthread.h>
#include <stdio.h>
#include <sys/resource.h>

static void* thread(void* a)
{
  (void)a;
  printf("thread stack: %zu\n", pthread_get_stacksize_np(pthread_self()));
  return 0;
}

int main(void)
{
  struct rlimit rl;
  pthread_attr_t at;
  pthread_t t;
  size_t s;

  getrlimit(RLIMIT_STACK, &rl);
  printf("RLIMIT_STACK: %llu\n", (unsigned long long)rl.rlim_cur);
  printf("main stack: %zu\n", pthread_get_stacksize_np(pthread_self()));
  pthread_attr_init(&at);
  pthread_attr_getstacksize(&at, &s);
  printf("default attribute: %zu\n", s);
  pthread_create(&t, 0, thread, 0);
  pthread_join(t, 0);

  // Recursion that needs 6 MiB of the main thread's stack.
  volatile char big[6 << 20];
  big[0] = 1;
  big[(6 << 20) - 1] = 1;
  puts("6 MiB on the main stack");
  return 0;
}
//--- stack-sizes.expected
RLIMIT_STACK: 8388608
main stack: 8388608
default attribute: 524288
thread stack: 524288
6 MiB on the main stack
//--- stack-guard.c
/* The stack of the main thread: a program may put a guard page at its lowest address, as Rust programs do before main, and
   use the rest of the stack down to it. */
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>

__attribute__((noinline)) static int deep(char* limit, int n) {
  char frame[4096];

  memset(frame, n, sizeof frame);
  __asm__ volatile("" : : "r"(frame) : "memory");
  return frame - 3 * sizeof frame < limit ? n : deep(limit, n + 1) + (frame[1] != (char)n);
}

int main(void) {
  char* top = pthread_get_stackaddr_np(pthread_self());
  size_t size = pthread_get_stacksize_np(pthread_self()), page = (size_t)getpagesize();
  char here;
  char* low = top - size;
  void* p;

  printf("in the stack: %d\n", &here < top && &here > low);
  p = mmap(low, page, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
  printf("guard page: %d\n", p == low);
  printf("used down to it: %d\n", deep(low + page, 0) > 1000);
  return p != low;
}
//--- stack-guard.expected
in the stack: 1
guard page: 1
used down to it: 1
//--- vm.c
/* vm_allocate, vm_remap (a copy of a page that is executable) and vm_deallocate, used by the
   trampolines of libgcc. Exit status 0 when everything works, 1 to 8 for the step that failed. */
typedef unsigned int u32;
int vm_allocate(u32 task, u32 *addr, u32 size, int flags);
int vm_deallocate(u32 task, u32 addr, u32 size);
int vm_remap(u32 task, u32 *target, u32 size, u32 mask, int flags, u32 src_task, u32 src, int copy,
             int *cur, int *max, int inherit);
extern u32 mach_task_self_;

/* Two instructions of a function, 8 bytes and 8 byte aligned: "mov r0, #42; bx lr" */
__asm__ (".text\n.p2align 14\n.globl _page_src\n_page_src:\n.arm\nmov r0, #42\nbx lr\n.space 16376\n");
extern char page_src[];

int main(void)
{
  u32 t = mach_task_self_, base = 0, target;
  int cur = 0, max = 0, i;
  int (*f)(void);
  if (vm_allocate(t, &base, 0x8000, 1) || !base || (base & 0xfff))
    return 1;
  ((int *) base)[0] = 7;                             /* the first page is writable */
  target = base + 0x4000;
  vm_deallocate(t, target, 0x4000);
  if (vm_remap(t, &target, 0x4000, 0, 0, t, (u32) page_src, 0, &cur, &max, 1) || target != base + 0x4000)
    return 2;
  if (!(cur & 4))
    return 3;
  f = (int (*)(void)) target;
  if (f() != 42)
    return 4;
  if (vm_remap(t, &target, 0x4000, 0, 0, t, (u32) page_src, 0, &cur, &max, 1) == 0)
    return 5;                                        /* the target is mapped: no overwrite */
  if (vm_remap(t, &target, 0x4000, 0, 0x4000, t, (u32) page_src, 0, &cur, &max, 1) || f() != 42)
    return 8;                                        /* VM_FLAGS_OVERWRITE replaces it */
  vm_deallocate(t, base, 0x8000);
  for (i = 0; i < 100; i++)                          /* the space is reused */
    {
      u32 a = 0;
      if (vm_allocate(t, &a, 0x100000, 1))
        return 6;
      vm_deallocate(t, a, 0x100000);
    }
  if (vm_allocate(t, &base, 0x1000, 1) || ((int *) base)[0] != 0)
    return 7;
  return 0;
}
//--- fault-access.c
/* The exception state of a SIGSEGV tells a read from a write, as AddressSanitizer reads it: x86_64 __es.__err
   bit 1 (__trapno 14; macOS 26 gives __err 4 for a read and 6 for a write of a null pointer), arm64 __es.__esr
   bit 6 (WnR) with the class of a data abort (0x24). */
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/ucontext.h>

static sigjmp_buf jb;
static volatile uint32_t err, trapno;

static void on_segv(int sig, siginfo_t* si, void* p) {
  ucontext_t* uc = p;

  (void)sig;
  (void)si;
#if defined(__x86_64__)
  err = uc->uc_mcontext->__es.__err;
  trapno = uc->uc_mcontext->__es.__trapno;
#elif defined(__arm64__)
  err = uc->uc_mcontext->__es.__esr;
#else
  (void)uc;
#endif
  siglongjmp(jb, 1);
}

int main(void) {
  struct sigaction sa = {0};
  volatile char* volatile null = 0;
  uint32_t rd, wr;

  sa.sa_sigaction = on_segv;
  sa.sa_flags = SA_SIGINFO;
  sigaction(SIGSEGV, &sa, 0);
  sigaction(SIGBUS, &sa, 0);
  if (!sigsetjmp(jb, 1))
    (void)*null;
  rd = err;
  if (!sigsetjmp(jb, 1))
    *null = 1;
  wr = err;
#if defined(__x86_64__)
  printf("read: trapno %u err %u\nwrite: trapno %u err %u\n", trapno, rd, trapno, wr);
  return !(rd == 4 && wr == 6 && trapno == 14);
#elif defined(__arm64__)
  printf("read: ec %#x wnr %u\nwrite: ec %#x wnr %u\n", rd >> 26, rd >> 6 & 1, wr >> 26, wr >> 6 & 1);
  return !(rd >> 26 == 0x24 && wr >> 26 == 0x24 && !(rd & 0x40) && (wr & 0x40));
#else
  printf("not checked\n");
  return 0;
#endif
}
//--- many-mappings.c
// Thousands of mappings and protections: Unicorn can only have about 1000 regions of memory for ARM and 4000 for x86.
// All mappings are used again and again, so that none of them stays in the emulator.
#include <libkern/OSCacheControl.h>
#include <ptrauth.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

enum { Functions = 800 };
#if defined(__x86_64__) || defined(__i386__)
enum { Mappings = 4500, Pages = 1000 };
#else
enum { Mappings = 1500, Pages = 1000 };
#endif
static unsigned char* m[Mappings];
static sigjmp_buf back;
static volatile sig_atomic_t signals;

static void onSignal(int sig) {
  signals++;
  siglongjmp(back, sig);
}

// The signal of a read or write of P, 0: none.
static int faults(volatile unsigned char* p, int write) {
  int sig = sigsetjmp(back, 1);

  if (sig == 0) {
    if (write) {
      *p = 7;
    } else {
      (void)*p;
    }
  }
  return sig;
}

// The code at P as a function, with the signature that a call checks on arm64e.
static int (*callable(unsigned char* p))(void) {
  return (int (*)(void))ptrauth_sign_unauthenticated((void*)p, ptrauth_key_asia, 0);
}

// A function that returns N.
static int (*function(unsigned char* p, int n))(void) {
#if defined(__x86_64__) || defined(__i386__)
  const uint32_t code[] = {0x000000b8 | (uint32_t)n << 8, 0xc300 | (uint32_t)n >> 24}; // mov eax, n; ret
#elif defined(__arm64__)
  const uint32_t code[] = {0x52800000 | (uint32_t)n << 5, 0xd65f03c0}; // mov w0, n; ret
#else
  const uint32_t code[] = {0xe3000000 | ((uint32_t)n & 0xf000) << 4 | ((uint32_t)n & 0xfff), 0xe12fff1e}; // movw r0, n
#endif
  memcpy(p, code, sizeof code);
  sys_icache_invalidate(p, sizeof code);
  return callable(p);
}

int main(void) {
  const size_t page = (size_t)getpagesize();
  int bad = 0;

  signal(SIGBUS, onSignal);
  signal(SIGSEGV, onSignal);

  for (int i = 0; i < Mappings; i++) {
    m[i] = mmap(NULL, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (m[i] == MAP_FAILED) {
      printf("mmap %d failed\n", i);
      return 1;
    }
    m[i][0] = (unsigned char)i;
    m[i][page - 1] = (unsigned char)(i >> 8);
  }
  for (int round = 0; round < 2; round++) {
    for (int k = 0; k < Mappings; k++) {
      const int i = round == 1 ? (int)((k * 2654435761u) % Mappings) : k;
      bad += m[i][0] != (unsigned char)i || m[i][page - 1] != (unsigned char)(i >> 8);
    }
  }
  printf("mappings: %d wrong\n", bad);

  // Every other page of one mapping is protected.
  unsigned char* a = mmap(NULL, Pages * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  for (int i = 0; i < Pages; i++) {
    a[i * page] = (unsigned char)(i * 3);
  }
  for (int i = 0; i < Pages; i += 2) {
    if (mprotect(a + i * page, page, i % 4 ? PROT_READ : PROT_NONE) != 0) {
      printf("mprotect %d failed\n", i);
      return 1;
    }
  }
  bad = 0;
  for (int i = 0; i < Pages; i++) {
    const int none = i % 4 == 0, readOnly = i % 4 == 2;
    if (i % 40 < 4) {
      bad += (faults(a + i * page + 1, 0) != 0) != none;
      bad += (faults(a + i * page + 1, 1) != 0) != (none || readOnly);
    }
    bad += !none && a[i * page] != (unsigned char)(i * 3);
  }
  printf("protections: %d wrong, %d signals\n", bad, (int)signals);

  // The pages join again, and the memory still has its contents.
  bad = mprotect(a, Pages * page, PROT_READ | PROT_WRITE) != 0;
  for (int i = 0; i < Pages; i++) {
    bad += a[i * page] != (unsigned char)(i * 3);
  }
  for (int i = 0; i < Mappings; i += 2) {
    bad += munmap(m[i], page) != 0;
  }
  for (int i = 1; i < Mappings; i += 2) {
    bad += m[i][0] != (unsigned char)i;
  }
  bad += faults(m[2], 0) == 0;
  printf("again: %d wrong\n", bad);

  // The same with code, which also changes.
  static unsigned char* f[Functions];
  bad = 0;
  for (int i = 0; i < Functions; i++) {
    f[i] = mmap(NULL, page, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON | MAP_JIT, -1, 0);
    if (f[i] == MAP_FAILED) {
      printf("mmap %d failed\n", i);
      return 1;
    }
    bad += function(f[i], i)() != i;
  }
  for (int i = 0; i < Functions; i++) {
    bad += callable(f[i])() != i;
    bad += function(f[i], i + 1)() != i + 1;
  }
  for (int i = Functions; i-- > 0;) {
    bad += callable(f[i])() != i + 1;
  }
  printf("code: %d wrong\n", bad);
  return 0;
}
//--- many-mappings.expected
mappings: 0 wrong
protections: 0 wrong, 75 signals
again: 0 wrong
code: 0 wrong
//--- code-again.c
// Code that has just run is replaced, and the program flushes the instruction cache. Some CPUs, such as the Cortex-A53,
// index that cache with the virtual address, so a flush at another address of the same memory misses the old code.
#include <libkern/OSCacheControl.h>
#include <ptrauth.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

enum { Functions = 1000, Rounds = 4 };

int main(void) {
  const size_t page = (size_t)getpagesize();
  int bad = 0;

  for (int i = 0; i < Functions; i++) {
    unsigned char* p = mmap(NULL, page, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON | MAP_JIT, -1, 0);
    if (p == MAP_FAILED) {
      printf("mmap %d failed\n", i);
      return 1;
    }
    p += page / 4 * (size_t)(i % 4);
    for (int k = 0; k < Rounds; k++) {
      const uint32_t n = (uint32_t)(i * 4 + k);
#if defined(__x86_64__) || defined(__i386__)
      const uint32_t code[] = {0x000000b8 | n << 8, 0xc300 | n >> 24}; // mov eax, n; ret
#elif defined(__arm64__)
      const uint32_t code[] = {0x52800000 | n << 5, 0xd65f03c0}; // mov w0, n; ret
#else
      const uint32_t code[] = {0xe3000000 | (n & 0xf000) << 4 | (n & 0xfff), 0xe12fff1e}; // movw r0, n; bx lr
#endif
      memcpy(p, code, sizeof code);
      sys_icache_invalidate(p, sizeof code);
      bad += ((int (*)(void))ptrauth_sign_unauthenticated((void*)p, ptrauth_key_asia, 0))() != (int)n;
    }
  }
  printf("%d wrong\n", bad);
  return bad != 0;
}
//--- code-again.expected
0 wrong
//--- file-ends.c
// A mapping reaches behind the end of its file, and the file grows and gets shorter: here, through the mapping of
// another process, and before a system call uses the memory. The results are those of macOS 26 on arm64.
#include <errno.h>
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

static sigjmp_buf back;
static void* volatile address;
static size_t page;
static int fd;

static void onSignal(int sig, siginfo_t* info, void* context) {
  (void)context;
  address = info->si_addr;
  siglongjmp(back, sig);
}

// The byte at P, -1 for a SIGBUS with this address, -2 for another signal.
static int get(volatile char* p) {
  const int sig = sigsetjmp(back, 1);
  return !sig ? *p : sig == SIGBUS && address == p ? -1 : -2;
}

static int put(volatile char* p, char v) {
  const int sig = sigsetjmp(back, 1);

  if (sig) {
    return sig == SIGBUS && address == p ? -1 : -2;
  }

  *p = v;
  return 0;
}

static void inFile(off_t at, char v) {
  if (pwrite(fd, &v, 1, at) != 1) {
    perror("pwrite");
  }
}

static void cutInChild(off_t size) {
  int status;
  const pid_t pid = fork();

  if (!pid) {
    _exit(ftruncate(fd, size) != 0);
  }

  waitpid(pid, &status, 0);

  if (status) {
    puts("the child failed");
  }
}

static int error(ssize_t n) {
  return n < 0 ? -errno : (int)n;
}

static void test(int flags, const char* kind, size_t pages) {
  ftruncate(fd, 0);
  ftruncate(fd, page + 100);
  inFile(page + 99, 5);
  char* m = mmap(NULL, pages * page, PROT_READ | PROT_WRITE, flags, fd, 0);

  if (m == MAP_FAILED) {
    perror("mmap");
    exit(1);
  }

  printf("%s, the last page: %d %d %d %d\n", kind, get(m + page + 99), get(m + page + 100), get(m + 2 * page - 1),
         put(m + 2 * page - 2, 1));
  printf("%s, behind the end: %d %d %d\n", kind, get(m + 2 * page), put(m + 2 * page + 8, 3),
         get(m + (pages - 1) * page));

  int p[2], zero = open("/dev/zero", O_RDONLY);
  pipe(p);
  printf("%s, calls behind the end: %d %d", kind, error(write(p[1], m + 3 * page, 10)),
         error(read(zero, m + 3 * page, 10)));
  printf(" %d %d\n", error(open(m + 3 * page, O_RDONLY)), error(read(zero, m + 2 * page - 10, 10)));

  ftruncate(fd, (off_t)(5 * page));
  inFile((off_t)(3 * page + 1), 7);
  printf("%s, grown: %d %d %d", kind, get(m + 2 * page), get(m + 3 * page + 1), put(m + 4 * page, 9));
  char c = 0;
  pread(fd, &c, 1, (off_t)(4 * page));
  printf(" %d %d\n", c, get(m + 5 * page));

  if (flags == MAP_SHARED) {
    inFile((off_t)(2 * page - 1), 6);
    printf("the last page has grown too: %d\n", get(m + 2 * page - 1));
  }

  ftruncate(fd, (off_t)page);
  printf("%s, cut: %d %d %d %d\n", kind, get(m), get(m + page), get(m + 2 * page), put(m + 2 * page, 1));
  ftruncate(fd, (off_t)(4 * page));
  inFile((off_t)(2 * page), 4);
  printf("%s, grown again: %d\n", kind, get(m + 2 * page));
  printf("%s, before the cut by a child: %d %d\n", kind, get(m + 3 * page), get(m + 2 * page + 1));
  cutInChild((off_t)page);
  printf("%s, after it: %d %d %d\n", kind, get(m + 3 * page), get(m + page), get(m));
  printf("%s, protected: %d", kind, mprotect(m, pages * page, PROT_READ));
  printf(" %d %d", get(m), get(m + 3 * page));
  printf(" msync: %d", msync(m, pages * page, MS_SYNC));
  printf(" munmap: %d\n", munmap(m, pages * page));
  close(p[0]);
  close(p[1]);
  close(zero);
}

int main(void) {
  char name[] = "/tmp/file-ends-XXXXXX";
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = onSignal;
  sa.sa_flags = SA_SIGINFO;
  sigaction(SIGBUS, &sa, NULL);
  sigaction(SIGSEGV, &sa, NULL);
  setvbuf(stdout, NULL, _IONBF, 0);
  page = (size_t)getpagesize();
  fd = mkstemp(name);

  if (fd < 0) {
    perror(name);
    return 1;
  }

  test(MAP_SHARED, "shared", 8);
  ftruncate(fd, 0);
  char* m = mmap(NULL, page, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  printf("empty: %d", get(m));
  ftruncate(fd, 10);
  printf(" %d %d %d\n", get(m), put(m + 9, 1), put(m + page - 1, 1));
  munmap(m, page);

  // Read-only, with a descriptor that is not open for writing.
  const int ro = open(name, O_RDONLY);
  m = mmap(NULL, 3 * page, PROT_READ, MAP_SHARED, ro, 0);
  printf("read only: %d %d", get(m + 9), get(m + page));
  ftruncate(fd, (off_t)(2 * page));
  inFile((off_t)page, 3);
  inFile((off_t)(page - 1), 2);
  printf(" %d %d %d", get(m + page), get(m + page - 1), get(m + 2 * page));
  printf(" %d\n", error(pread(fd, m, 1, 0)));
  munmap(m, 3 * page);
  close(ro);
  close(fd);
  unlink(name);
  return 0;
}
//--- file-ends.expected
shared, the last page: 5 0 0 0
shared, behind the end: -1 -1 -1
shared, calls behind the end: -14 -14 -14 10
shared, grown: 0 7 0 9 -1
the last page has grown too: 6
shared, cut: 0 -1 -1 -1
shared, grown again: 4
shared, before the cut by a child: 0 0
shared, after it: -1 -1 0
shared, protected: 0 0 -1 msync: 0 munmap: 0
empty: -1 0 0 0
read only: 1 -1 3 2 -1 -14
//--- private-file-kept.c
// A private mapping keeps the contents of a file up to 1 MB when the program changes the file in one of these ways.
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static char name[] = "/tmp/private-file-kept-XXXXXX";
static size_t size;

static void fill(int fd, char v) {
  char* data = malloc(size);
  memset(data, v, size);
  pwrite(fd, data, size, 0);
  free(data);
}

static char* map(int fd) {
  char* m = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);

  if (m == MAP_FAILED) {
    perror("mmap");
    exit(1);
  }

  return m;
}

static void check(const char* what, char* m) {
  size_t kept = 0;

  for (size_t i = 0; i < size; i += 512) {
    kept += m[i] == 1;
  }

  printf("%zu KB, %s: %s\n", size >> 10, what, kept == (size + 511) / 512 ? "kept" : "changed");
  munmap(m, size);
}

// A new file with ones, open for reading only.
static int start(void) {
  int fd = open(name, O_RDWR | O_CREAT | O_TRUNC, 0600);
  fill(fd, 1);
  close(fd);
  return open(name, O_RDONLY);
}

int main(void) {
  static const size_t sizes[] = {40 << 10, 300 << 10, 1000 << 10};
  close(mkstemp(name));

  for (int i = 0; i < 3; i++) {
    size = sizes[i];
    int fd = start(), out;
    char* m = map(fd);
    out = open(name, O_WRONLY);
    fill(out, 2);
    check("opened for writing after the mmap", m);
    close(out);
    close(fd);

    fd = start();
    out = open(name, O_RDWR);
    m = map(fd);
    fill(out, 2);
    check("open for writing before the mmap", m);
    close(out);
    close(fd);

    fd = start();
    out = open(name, O_RDWR);
    m = map(out);
    fill(out, 2);
    check("the same descriptor", m);
    close(out);
    close(fd);

    fd = start();
    out = open(name, O_RDWR);
    char* shared = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, out, 0);
    close(out);
    m = map(fd);
    m[0] == 1 ? (void)0 : (void)puts("wrong contents");
    memset(shared, 2, size);
    check("a shared mapping", m);
    munmap(shared, size);
    close(fd);

    fd = start();
    m = map(fd);
    out = open(name, O_WRONLY | O_TRUNC);
    check("O_TRUNC", m);
    close(out);
    close(fd);

    fd = start();
    m = map(fd);
    truncate(name, 100);
    check("truncate", m);
    close(fd);

    fd = start();
    m = map(fd);
    close(fd);
    unlink(name);
    close(start());
    check("another file with the name", m);
  }

  unlink(name);
  return 0;
}
//--- private-file-kept.expected
40 KB, opened for writing after the mmap: kept
40 KB, open for writing before the mmap: kept
40 KB, the same descriptor: kept
40 KB, a shared mapping: kept
40 KB, O_TRUNC: kept
40 KB, truncate: kept
40 KB, another file with the name: kept
300 KB, opened for writing after the mmap: kept
300 KB, open for writing before the mmap: kept
300 KB, the same descriptor: kept
300 KB, a shared mapping: kept
300 KB, O_TRUNC: kept
300 KB, truncate: kept
300 KB, another file with the name: kept
1000 KB, opened for writing after the mmap: kept
1000 KB, open for writing before the mmap: kept
1000 KB, the same descriptor: kept
1000 KB, a shared mapping: kept
1000 KB, O_TRUNC: kept
1000 KB, truncate: kept
1000 KB, another file with the name: kept
//--- private-file.c
// A private mapping of a large file: only the pages that are used are read, and only those that are written are copied.
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

enum { Threads = 4 };
static const size_t Size = (size_t)64 << 20;
static size_t page;
static char* m;
static int fd;
static sigjmp_buf back;

static void onSignal(int sig) {
  siglongjmp(back, sig);
}

static int get(volatile char* p) {
  const int sig = sigsetjmp(back, 1);
  return sig ? -sig : *p;
}

static int put(volatile char* p, char v) {
  const int sig = sigsetjmp(back, 1);

  if (sig) {
    return -sig;
  }

  *p = v;
  return 0;
}

static void inFile(off_t at, char v) {
  if (pwrite(fd, &v, 1, at) != 1) {
    perror("pwrite");
  }
}

static char fromFile(off_t at) {
  char c = -1;
  pread(fd, &c, 1, at);
  return c;
}

// All threads write to the same pages, each to its own bytes.
static void* writer(void* arg) {
  const size_t n = (size_t)arg;

  for (size_t at = (size_t)16 << 20; at < (size_t)20 << 20; at += 4096) {
    m[at + n * 8] = (char)(n + 1);
  }

  return NULL;
}

static int child(int end) {
  int status;
  const pid_t pid = fork();

  if (!pid) {
    int ok = m[page] == 21 && m[page + 1] == 0 && m[2 * page + 5] == 0;
    m[page + 1] = 9;
    m[3 * page] = 9;
    m[3 * page + 1] = 9;
    _exit(ok ? end : 1);
  }

  waitpid(pid, &status, 0);
  return WEXITSTATUS(status);
}

int main(void) {
  char name[] = "/tmp/private-file-XXXXXX";
  signal(SIGBUS, onSignal);
  signal(SIGSEGV, onSignal);
  setvbuf(stdout, NULL, _IONBF, 0);
  page = (size_t)getpagesize();
  fd = mkstemp(name);

  if (fd < 0 || ftruncate(fd, (off_t)Size) != 0) {
    perror(name);
    return 1;
  }

  inFile((off_t)page, 1);
  inFile((off_t)(Size - 1), 2);
  m = mmap(NULL, Size + 2 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);

  if (m == MAP_FAILED) {
    perror("mmap");
    return 1;
  }

  printf("contents: %d %d %d\n", m[page], m[Size - 1], get(m + Size));
  m[page] = 21;
  printf("written: %d, in the file: %d\n", m[page], fromFile((off_t)page));
  inFile((off_t)page, 3);
  printf("the file changed: %d\n", m[page]);
  printf("child: %d\n", child(4));
  printf("after the child: %d %d\n", m[page + 1], m[3 * page]);

  int zero = open("/dev/urandom", O_RDONLY), p[2];
  pipe(p);
  memset(m + 5 * page, 1, 3);
  printf("read into it: %zd\n", read(zero, m + 40 * page - 5000, 10000));
  int sum = 0;

  for (size_t i = 0; i < 10000; i++) {
    sum += m[40 * page - 5000 + i] != 0;
  }

  printf("filled: %d, in the file: %d\n", sum > 9000, fromFile((off_t)(40 * page)));
  printf("write from it: %zd", write(p[1], m + page, 1));
  char c = 0;
  read(p[0], &c, 1);
  printf(" %d\n", c);

  pthread_t t[Threads];
  int wrong = 0;

  for (size_t i = 0; i < Threads; i++) {
    pthread_create(&t[i], NULL, writer, (void*)i);
  }

  for (size_t i = 0; i < Threads; i++) {
    pthread_join(t[i], NULL);
  }

  for (size_t at = (size_t)16 << 20; at < (size_t)20 << 20; at += 4096) {
    for (int i = 0; i < Threads; i++) {
      wrong += m[at + (size_t)i * 8] != i + 1;
    }
  }

  printf("threads: %d wrong\n", wrong);
  printf("read only: %d", mprotect(m, 64 * page, PROT_READ));
  printf(" %d %d %d\n", get(m + page), put(m + page, 1), put(m + 50 * page, 1));
  printf("writable: %d", mprotect(m, 64 * page, PROT_READ | PROT_WRITE));
  printf(" %d %d", put(m + page, 11), put(m + 50 * page, 12));
  printf(" %d %d\n", m[page], m[50 * page]);
  ftruncate(fd, (off_t)page);
  printf("cut: %d %d %d %d\n", get(m + page), get(m + 5 * page + 1), get(m + Size / 2), put(m + Size / 2, 1));
  printf("read into it: %zd\n", read(zero, m + Size / 2, 10));
  printf("munmap: %d\n", munmap(m, Size + 2 * page));

  // The program cuts a file of which it has unmapped the start and a part of the middle of the mapping.
  ftruncate(fd, (off_t)Size);
  m = mmap(NULL, Size, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);

  if (m == MAP_FAILED) {
    perror("mmap");
    return 1;
  }

  m[2 * page] = 31;
  m[9 * page] = 32;
  printf("holes: %d %d\n", munmap(m, page), munmap(m + 4 * page, 4 * page));
  ftruncate(fd, 0);
  printf("cut: %d %d %d\n", get(m + 2 * page), get(m + 9 * page), get(m + Size / 2));
  printf("munmap: %d\n", munmap(m, Size));

  // Another large file takes the place of the start of a mapping. The program cuts the first file then.
  const size_t start = (size_t)2 << 20;
  char other[] = "/tmp/private-file-XXXXXX";
  const int fd2 = mkstemp(other);

  if (fd2 < 0 || ftruncate(fd2, (off_t)start) != 0 || pwrite(fd2, ")", 1, (off_t)page) != 1) {
    perror(other);
    return 1;
  }

  ftruncate(fd, (off_t)Size);
  m = mmap(NULL, Size, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);

  if (m == MAP_FAILED) {
    perror("mmap");
    return 1;
  }

  m[start + page] = 34;
  printf("unmapped: %d\n", munmap(m, start));
  printf("taken: %d\n", mmap(m, start, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, fd2, 0) == (void*)m);
  ftruncate(fd, 0);
  printf("cut: %d %d %d\n", get(m + start + page), get(m + Size / 2), get(m + page));
  printf("munmap: %d\n", munmap(m, Size));
  close(fd);
  close(fd2);
  unlink(name);
  unlink(other);
  return 0;
}
//--- private-file.expected
contents: 1 2 -10
written: 21, in the file: 1
the file changed: 21
child: 4
after the child: 0 0
read into it: 10000
filled: 1, in the file: 0
write from it: 1 21
threads: 0 wrong
read only: 0 21 -10 -10
writable: 0 0 0 11 12
cut: 11 1 0 0
read into it: 10
munmap: 0
holes: 0 0
cut: 31 32 0
munmap: 0
unmapped: 0
taken: 1
cut: 34 0 41
munmap: 0
//--- host-mappings.c
// More ranges with a protection of their own than Linux allows a process to have (vm.max_map_count, 65530): mprotect
// fails with ENOMEM then, munmap does not, and the program goes on.
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

enum { Pages = 100000 };

int main(void) {
  const size_t page = (size_t)getpagesize();
  char* m = mmap(NULL, Pages * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);

  if (m == MAP_FAILED) {
    perror("mmap");
    return 1;
  }

  for (size_t i = 0; i < Pages; i += 1000) {
    m[i * page] = 1;
  }

  size_t i = 0;

  while (i < Pages && mprotect(m + i * page, page, PROT_READ) == 0) {
    i += 2;
  }

  printf("protected: %s\n", i >= Pages || (i > 40000 && errno == ENOMEM) ? "ok" : strerror(errno));
  printf("written: %d\n", m[page] = 2);
  printf("all: %d\n", mprotect(m, Pages * page, PROT_READ | PROT_WRITE));

  int wrong = 0;

  for (i = 0; i < Pages; i += 1000) {
    wrong += m[i * page]++ != 1;
  }

  for (i = 0; i < Pages; i += 2) {
    wrong += munmap(m + i * page, page) != 0;
  }

  for (i = 1; i < Pages; i += 1000) {
    wrong += m[i * page] != (i == 1 ? 2 : 0);
  }

  printf("unmapped: %d wrong\n", wrong);
  printf("the rest: %d\n", munmap(m, Pages * page));
  m = mmap(NULL, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  printf("a new mapping: %d\n", m != MAP_FAILED && m[0] == 0);
  return 0;
}
//--- host-mappings.expected
protected: ok
written: 2
all: 0
unmapped: 0 wrong
the rest: 0
a new mapping: 1
