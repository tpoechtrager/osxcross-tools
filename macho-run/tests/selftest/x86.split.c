/* Instructions, the ABI and the CPU of x86_64 and i386. */
//--- x86-sse.c
/* SSE and x87: double and float arithmetic, a vector of four floats, long double, conversions. */
#include <math.h>
typedef float v4 __attribute__((vector_size(16)));
int main(void)
{
  volatile double d = 2.5;
  volatile float f = 1.5f;
  volatile long double l = 3.25L;
  v4 a = {1, 2, 3, 4}, b = {10, 20, 30, 40};
  v4 c = a * b + a;
  if (c[0] != 11 || c[3] != 164) return 1;
  if (d * 4 != 10.0 || f * 2 != 3.0f) return 2;
  if (l * 4 != 13.0L || (double) l != 3.25) return 3;
  if ((long long) (d * 1e10) != 25000000000LL) return 4;
  if (sqrt(d * 10) != 5.0 || (int) (f + 0.7f) != 2) return 5;
  volatile unsigned long long u = 0xfedcba9876543210ULL;
  if ((long double) u < 1.8e19L) return 6;
  if ((double) u != 18364758544493064720.0) return 7;
  return 0;
}
//--- x86-int128.c
/* __int128 division and multiplication (compiler-rt helpers) and atomics (lock prefix). */
int main(void)
{
  volatile unsigned __int128 a = ((unsigned __int128) 0x123456789abcdefULL << 64) | 0xfedcba9876543210ULL;
  volatile unsigned __int128 b = 0x1000000007ULL;
  unsigned __int128 q = a / b, r = a % b;
  if (q * b + r != a) return 1;
  volatile __int128 s = -12345678901234567LL;
  if (s * 1000000007 / 1000000007 != s) return 2;
  volatile int x = 5;
  if (__atomic_fetch_add(&x, 3, __ATOMIC_SEQ_CST) != 5 || x != 8) return 3;
  int e = 8;
  if (!__atomic_compare_exchange_n(&x, &e, 20, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST) || x != 20) return 4;
  return 0;
}
//--- x86-x87.c
/* A program and its threads start with the default floating-point state of Darwin: the x87 control word 0x37f
   (64-bit precision, round to nearest, all exceptions masked) and the SSE control register 0x1f80. */
#include <pthread.h>

static int check(void) {
  unsigned short cw;
  unsigned mx;
  volatile long double a = 1.0L, b = 3.0L, c;

  __asm__ volatile("fnstcw %0" : "=m"(cw));
  __asm__ volatile("stmxcsr %0" : "=m"(mx));
  if (cw != 0x37f)
    return 1;
  if (mx != 0x1f80)
    return 2;
  /* long double has 64 bits: 1/3 * 3 - 1 is below 1e-18 (about 1e-8 at the 24 bits of the state without fninit) */
  c = a / b;
  c = c * b - a;
  if (c > 1e-18L || c < -1e-18L)
    return 3;
  return 0;
}

static void* thread(void* arg) {
  return (void*)(long)check();
}

int main(void) {
  pthread_t t;
  void* r;
  int e = check();

  if (e)
    return e;
  if (pthread_create(&t, 0, thread, 0) || pthread_join(t, &r))
    return 4;
  return r ? 10 + (int)(long)r : 0;
}
//--- x86-movaps.c
/* movaps at an address that is not 16 byte aligned: #GP, 121 in the emulator (SIGSEGV, 112, with --native). */
static char buf[64] __attribute__((aligned(16)));
int main(void)
{
  volatile char *p = buf + 4;
  __asm__ volatile("movaps (%0), %%xmm0" : : "r"(p) : "xmm0");
  return 0;
}
//--- x86-commpage.c
// The comm page of x86_64 macOS (0x7fffffe00000): the signature and the CPU capabilities, which Apple's tools read
// directly. The translation bit (62, Rosetta) must be clear. Exit code 0 when all checks pass, else the number of the
// first failed check.
#include <stdint.h>
#include <string.h>

#define COMM_PAGE 0x7fffffe00000ull

int main(void) {
  const volatile char* page = (const volatile char*)COMM_PAGE;
  char sig[16];

  for (int i = 0; i < 16; i++)
    sig[i] = page[i];

  if (memcmp(sig, "commpage 64-bit", 15))
    return 1;

  uint64_t caps = *(const volatile uint64_t*)(COMM_PAGE + 0x10);

  if (caps & (1ull << 62))
    return 2;

  if (!(caps & 0x4) || !(caps & 0x200)) // SSE2 and 64 bit
    return 3;

  if (((caps >> 16) & 0xff) == 0) // the number of CPUs
    return 4;

  if (*(const volatile uint16_t*)(COMM_PAGE + 0x1e) == 0)
    return 5;
  return 0;
}
//--- x86-tls.c
/* Thread-local variables of Clang: TLV descriptors, the thunk __tlv_bootstrap (one thread). */
__thread int a = 5;
__thread long long b;
__thread char buf[64] = "hello";
static __thread double dd = 1.5;
int main(void)
{
  a += 3;
  b = (long long) a << 33;
  buf[0] = 'J';
  dd *= a;
  return a == 8 && b == 8LL << 33 && buf[0] == 'J' && buf[1] == 'e' && dd == 12.0 ? 0 : 1;
}
//--- x86-vm.c
/* vm_allocate, vm_remap (a copy of a page that is executable) and vm_deallocate, used by the
   trampolines of libgcc. Pages are 4 KB on x86_64. Exit status 0 when everything works, 1 to 6 for
   the step that failed. */
typedef unsigned int port_t;
typedef unsigned long vmaddr;
int vm_allocate(port_t task, vmaddr *addr, vmaddr size, int flags);
int vm_deallocate(port_t task, vmaddr addr, vmaddr size);
int vm_remap(port_t task, vmaddr *target, vmaddr size, vmaddr mask, int flags, port_t src_task, vmaddr src,
             int copy, int *cur, int *max, int inherit);
extern port_t mach_task_self_;

/* A function of a page of its own: "mov $42, %eax; ret". */
__asm__ (".text\n.p2align 12\n.globl _page_src\n_page_src:\nmovl $42, %eax\nret\n.space 4088\n");
extern char page_src[];

int main(void)
{
  port_t t = mach_task_self_;
  vmaddr base = 0, target;
  int cur = 0, max = 0;
  int (*f)(void);
  if (vm_allocate(t, &base, 0x2000, 1) || !base || (base & 0xfff))
    return 1;
  ((int *) base)[0] = 7;
  target = base + 0x1000;
  vm_deallocate(t, target, 0x1000);
  if (vm_remap(t, &target, 0x1000, 0, 0, t, (vmaddr) page_src, 0, &cur, &max, 1) || target != base + 0x1000)
    return 2;
  if (!(cur & 4))
    return 3;
  f = (int (*)(void)) target;
  if (f() != 42)
    return 4;
  if (vm_remap(t, &target, 0x1000, 0, 0x4000, t, (vmaddr) page_src, 0, &cur, &max, 1) || f() != 42)
    return 6;                                        /* VM_FLAGS_OVERWRITE replaces a mapped page */
  if (vm_deallocate(t, base, 0x2000))
    return 5;
  return 0;
}
//--- x86-lock.c
/* Threads: lock cmpxchg and xadd between threads, with a spin lock (the x86 counterpart of thr-excl). */
#include <pthread.h>
static volatile int lock, counter, atomics; /* counter belongs to the lock, atomics is only changed atomically */
static void *work(void *arg)
{
  (void) arg;
  for (int i = 0; i < 2000; i++)
    {
      while (__atomic_exchange_n(&lock, 1, __ATOMIC_ACQUIRE))
        ;
      counter++;
      __atomic_store_n(&lock, 0, __ATOMIC_RELEASE);
      __atomic_fetch_add(&atomics, 1, __ATOMIC_SEQ_CST);
    }
  return 0;
}
int main(void)
{
  pthread_t t[3];
  for (int i = 0; i < 3; i++)
    pthread_create(&t[i], 0, work, 0);
  work(0);
  for (int i = 0; i < 3; i++)
    pthread_join(t[i], 0);
  return counter == 8000 && atomics == 8000 ? 0 : 1;
}
//--- i386-stack.c
/* The i386 ABI of Darwin: the stack is 16 byte aligned at every call, in main and in the start function of a
   thread, which gets its argument on the stack (cdecl). Clang relies on it for SSE spills (movaps) and does not
   realign the stack; Unicorn does not fault on a movaps at an unaligned address, so the test reads the frame
   pointer: ebp + 8 is the stack pointer of the call. Exit status 0 when everything works, 1 to 6 for the check
   that failed. */
#include <pthread.h>
#include <stdint.h>
#include <string.h>

__attribute__((noinline)) static int aligned_local(void)
{
  return (((uintptr_t) __builtin_frame_address(0) + 8) & 15) == 0;
}

static void *thread_main(void *arg)
{
  if (!aligned_local())
    return (void *) 2;
  return (void *) ((uintptr_t) arg + 1);
}

int main(int argc, char **argv, char **envp)
{
  pthread_t t;
  void *r;

  if (!aligned_local())
    return 1;
  if (argc != 2 || strcmp(argv[1], "arg1") || argv[2] || envp[0])
    return 3;
  if (pthread_create(&t, 0, thread_main, (void *) 41))
    return 4;
  if (pthread_join(t, &r))
    return 5;
  return r == (void *) 42 ? 0 : 6;
}
//--- i386-cpu.c
/* The processor of --cpu for i386: penryn (the default, as Clang's for macOS 10.12) has SSE4.1, coreduo (the first
   Intel Macs, Clang's yonah) has SSE3 but neither SSSE3 nor SSE4.1. CPU=coreduo in the environment selects the
   second expectation. Exit status 0 when cpuid matches, 1 to 3 otherwise. */
#include <stdlib.h>
#include <string.h>

int main(void)
{
  unsigned a = 1, b, c, d;
  const char *cpu = getenv("CPU");

  __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
  if (!(d & (1u << 26)) || !(c & 1))  /* SSE2, SSE3 */
    return 1;
  if (cpu && !strcmp(cpu, "coreduo"))
    return c & ((1u << 9) | (1u << 19)) ? 2 : 0;  /* SSSE3, SSE4.1 */
  return c & (1u << 19) ? 0 : 3;
}
