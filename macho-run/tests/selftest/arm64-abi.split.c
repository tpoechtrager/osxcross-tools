/* Instructions, the ABI and thread-local variables on arm64 and arm64_32 (a64-tlv also on 32-bit ARM). */
//--- a64-fp.c
/* Double precision and single precision arithmetic in the FP registers (d0-d7 are the arguments). */
static double mul(double a, double b) { return a * b + 0.25; }
static float fmix(float a, float b) { return a / b - 0.5f; }
int main(void)
{
  volatile double x = 1.5, y = 2.0;
  volatile float p = 3.0f, q = 4.0f;
  if (mul(x, y) != 3.25) return 1;
  if (fmix(p, q) != 0.25f) return 2;
  if ((int) (x * 10.0) != 15) return 3;
  return 0;
}
//--- a64-neon.c
/* NEON: integer and single precision vectors. */
#include <arm_neon.h>
int main(void)
{
  int32x4_t a = { 1, 2, 3, 4 }, b = { 10, 20, 30, 40 };
  int32x4_t s = vaddq_s32(a, b);
  float32x4_t f = vdupq_n_f32(1.5f);
  float32x4_t g = vmulq_f32(f, vdupq_n_f32(4.0f));
  uint8x16_t m = vdupq_n_u8(3);
  if (vgetq_lane_s32(s, 0) != 11 || vgetq_lane_s32(s, 3) != 44) return 1;
  if (vgetq_lane_f32(g, 2) != 6.0f) return 2;
  if (vaddvq_u8(m) != 48) return 3;
  return 0;
}
//--- a64-movi.c
/* Vector immediates of MOVI. Unicorn 2.1.4 on a 32-bit x86 host gets them wrong without
   src/loader/patches/unicorn-2.1.4-x86-host-movi.patch. */
#include <stdint.h>

#define CHECK(n, insn, want) \
  do { \
    uint64_t lo, hi; \
    __asm__ volatile(insn "\n fmov %0, d0\n mov %1, v0.d[1]" : "=r"(lo), "=r"(hi) : : "v0"); \
    if (lo != want##ull || hi != want##ull) return n; \
  } while (0)

#define CHECK_D(n, insn, want) \
  do { \
    uint64_t lo; \
    __asm__ volatile(insn "\n fmov %0, d0" : "=r"(lo) : : "v0"); \
    if (lo != want##ull) return n; \
  } while (0)

int main(void)
{
  CHECK(1, "movi v0.2d, #0xffffffff00000000", 0xffffffff00000000);
  CHECK(2, "movi v0.2d, #0x00000000000000ff", 0x00000000000000ff);
  CHECK(3, "movi v0.4s, #0x12", 0x0000001200000012);
  CHECK(4, "movi v0.8h, #0x12", 0x0012001200120012);
  CHECK(5, "movi v0.16b, #0x12", 0x1212121212121212);
  CHECK(6, "movi v0.2d, #0x0000ffff0000ffff", 0x0000ffff0000ffff);
  CHECK(7, "mvni v0.4s, #0x12", 0xffffffedffffffed);
  CHECK_D(8, "movi d0, #0xffffffff00000000", 0xffffffff00000000);
  CHECK_D(9, "movi v0.2s, #0x12", 0x0000001200000012);
  return 0;
}
//--- a64-sp.c
/* The stack pointer is 16 byte aligned at every call (arm64 requires it for memory access). */
#include <stdint.h>
static uintptr_t __attribute__ ((naked, noinline)) getsp (void)
{
  __asm__ ("mov x0, sp\n\tret");
}
static int __attribute__ ((noinline)) deep (int n)
{
  volatile char pad[24];
  pad[0] = (char) n;
  if (n == 0)
    return (int) (getsp () & 15);
  return deep (n - 1) | (int) (getsp () & 15);
}
int main(void) { return deep(20); }
//--- a64-setjmp.c
/* setjmp and longjmp keep the callee saved registers and the stack, and return the value. */
#include <setjmp.h>
static jmp_buf jb;
static double keep(int n)
{
  volatile double d = 2.5;
  volatile int k = 0;
  if (setjmp(jb) == 0)
    {
      k = 7;
      d = d * n;
      longjmp(jb, 9);
    }
  return d + k;
}
int main(void)
{
  volatile int a = 1, b = 2, c = 3;
  int r = (int) keep(4);
  if (r != 17) return 1;
  if (a + b + c != 6) return 2;
  return 0;
}
//--- a64-varargs.c
/* Variable arguments: on Darwin arm64 they are all on the stack. The callee sums what it reads. */
#include <stdarg.h>
#include <stdio.h>
static long long sum(int n, ...)
{
  va_list ap;
  long long s = 0;
  int i;
  va_start(ap, n);
  for (i = 0; i < n; i++)
    {
      int kind = i % 3;
      if (kind == 0) s += va_arg(ap, int);
      else if (kind == 1) s += va_arg(ap, long long);
      else s += (long long) va_arg(ap, double);
    }
  va_end(ap);
  return s;
}
int main(void)
{
  if (sum(6, 1, 2LL, 3.0, 4, 5LL, 6.0) != 21) return 1;
  if (sum(1, 9) != 9) return 2;
  printf("%d %s %.1f\n", 1, "two", 3.0);
  return 0;
}
//--- a64-vm.c
/* vm_allocate, vm_remap (a copy of a page that is executable) and vm_deallocate, used by the
   trampolines of libgcc. Pages are 16 KB on arm64. Exit status 0 when everything works, 1 to 6 for
   the step that failed. */
#include <ptrauth.h>
typedef unsigned int port_t;
typedef unsigned long vmaddr;
int vm_allocate(port_t task, vmaddr *addr, vmaddr size, int flags);
int vm_deallocate(port_t task, vmaddr addr, vmaddr size);
int vm_remap(port_t task, vmaddr *target, vmaddr size, vmaddr mask, int flags, port_t src_task, vmaddr src,
             int copy, int *cur, int *max, int inherit);
extern port_t mach_task_self_;

/* Two instructions of a function: "mov w0, #42; ret", then one page of 16 KB. */
__asm__ (".text\n.p2align 14\n.globl _page_src\n_page_src:\nmov w0, #42\nret\n.space 16376\n");
extern char page_src[];

int main(void)
{
  port_t t = mach_task_self_;
  vmaddr base = 0, target;
  int cur = 0, max = 0;
  int (*f)(void);
  if (vm_allocate(t, &base, 0x8000, 1) || !base || (base & 0x3fff))
    return 1;
  ((int *) base)[0] = 7;                             /* the first page is writable */
  target = base + 0x4000;
  vm_deallocate(t, target, 0x4000);
  if (vm_remap(t, &target, 0x4000, 0, 0, t, (vmaddr) page_src, 0, &cur, &max, 1) || target != base + 0x4000)
    return 2;
  if (!(cur & 4))
    return 3;
  f = (int (*)(void)) ptrauth_sign_unauthenticated((void *) target, ptrauth_key_asia, 0);
  if (f() != 42)
    return 4;
  if (vm_remap(t, &target, 0x4000, 0, 0x4000, t, (vmaddr) page_src, 0, &cur, &max, 1) || f() != 42)
    return 6;                                        /* VM_FLAGS_OVERWRITE replaces a mapped page */
  if (vm_deallocate(t, base, 0x8000))
    return 5;
  return 0;
}
//--- a64-tlv.c
/* Thread-local variables of arm64 and 32-bit ARM (Darwin descriptors): the alignment of the section is kept, and
   _tlv_atexit runs its functions when a thread ends, last one first, and for the main thread at exit,
   before the atexit handlers. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

extern void _tlv_atexit(void (*)(void*), void*);

static __thread char c = 1;
static __thread char big[100] __attribute__((aligned(256))) = {1};
static __thread int zero;
static int order[8], n;
static int main_dtor_ran;

static void dtor(void* arg) {
  order[n++] = (int)(long)arg;
}

static void* work(void* arg) {
  (void)arg;
  _tlv_atexit(dtor, (void*)1);
  _tlv_atexit(dtor, (void*)2);
  if ((unsigned long)big % 256 || big[0] != 1 || zero || c != 1)
    order[7] = 99;
  return 0;
}

static void main_dtor(void* arg) {
  (void)arg;
  main_dtor_ran = 1;
}

static void at_exit(void) {
  _exit(main_dtor_ran ? 0 : 3);
}

int main(void) {
  pthread_t t;

  if ((unsigned long)big % 256 || big[0] != 1 || zero || c != 1)
    return 1;
  pthread_create(&t, 0, work, 0);
  pthread_join(t, 0);
  if (n != 2 || order[0] != 2 || order[1] != 1 || order[7])
    return 2;
  atexit(at_exit);
  _tlv_atexit(main_dtor, 0);
  return 0;
}
//--- a32-highfetch.c
/* arm64_32: the processor takes 32 bit addresses. A branch to an address with garbage in the upper half
   (Clang's code for indirect goto has it, from an 8 byte load of a 4 byte constant) goes to the low half. */
#include <stdint.h>
static int target(void) { return 42; }
int main(void)
{
  uint64_t a = (uint32_t) (uintptr_t) target | 0x7777000000000000ull;
  int r;
  __asm__ volatile ("mov x9, %1\n\tblr x9\n\tmov %w0, w0" : "=r" (r) : "r" (a) : "x0", "x9", "x30", "memory");
  return r == 42 ? 0 : 1;
}
//--- a32-upper.c
/* arm64_32: the upper half of an argument register is undefined. The calls of the loader that wait, wake and read
   the clock get garbage there, which a C call never leaves behind. -1 stays no time limit. */
#include <pthread.h>
#include <stdint.h>
#include <unistd.h>

#define UPPER 0x5555555500000000ull

static long call(uint64_t number, uint64_t a0, uint64_t a1, uint64_t a2)
{
  register uint64_t x0 __asm__("x0") = a0 | UPPER;
  register uint64_t x1 __asm__("x1") = a1 | UPPER;
  register uint64_t x2 __asm__("x2") = a2 | UPPER;
  register uint64_t x16 __asm__("x16") = number;
  __asm__ volatile("svc #0x80" : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x16) : : "memory", "cc");
  return (long)x0;
}

enum { FWAIT = 0x1011, FWAKE = 0x1012, CLOCK = 0x1016 };

static volatile unsigned word = 1;

static void *waker(void *arg)
{
  usleep(100000);
  word = 2;
  call(FWAKE, (uintptr_t)&word, 0xffffffffu, 0); /* -1: all */
  return arg;
}

int main(void)
{
  pthread_t t;
  uint32_t a = (uint32_t)(uintptr_t)&word;

  if (call(FWAIT, a, 1, 1000) != 1) /* 1 ms: timeout */
    return 1;
  if (call(FWAIT, a, 7, 1000) != 2) /* the word differs */
    return 2;
  if (call(FWAKE, a, 1, 0) != 0) /* nobody waits */
    return 3;
  if (!call(CLOCK, 1, 0, 0))
    return 4;
  if (pthread_create(&t, 0, waker, 0))
    return 5;
  while (word == 1)
    if (call(FWAIT, a, 1, 0xffffffffu) == 1) /* -1: no timeout */
      return 6;
  pthread_join(t, 0);
  return 0;
}
//--- a32-tls.c
/* arm64_32: thread-local variables (native, one thread). */
__thread int a = 5;
__thread long long b;
__thread char buf[64] = "hello";
int main(void)
{
  a += 3;
  b = (long long) a << 33;
  buf[0] = 'J';
  return a == 8 && b == 8LL << 33 && buf[0] == 'J' && buf[1] == 'e' ? 0 : 1;
}
//--- a32-ilp32.c
/* arm64_32 (ILP32 on AArch64): 4 byte pointers, long and size_t, 8 byte long long and double. Variable
   arguments are packed on the stack by their size (4 and 8 byte slots, 8 byte alignment for the 8 byte ones),
   a va_list is one pointer. Structures that hold pointers are passed and returned by value. */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct two { void *p; long l; };
struct mix { char c; long long ll; void *p; };

static long long sum(int n, ...)
{
  va_list ap;
  long long s = 0;
  int i;
  va_start(ap, n);
  for (i = 0; i < n; i++)
    {
      switch (i % 5)
	{
	case 0: s += va_arg(ap, int); break;
	case 1: s += va_arg(ap, long); break;
	case 2: s += va_arg(ap, long long); break;
	case 3: s += (long long) va_arg(ap, double); break;
	default: s += (uintptr_t) va_arg(ap, void *); break;
	}
    }
  va_end(ap);
  return s;
}

static struct two swap(struct two t)
{
  struct two r = { (void *) (uintptr_t) t.l, (long) (uintptr_t) t.p };
  return r;
}

/* The address of the argument area: what the callee sees of the stack slots. */
static ptrdiff_t slots(int n, ...)
{
  va_list ap;
  char *a, *b;
  va_start(ap, n);
  a = (char *) ap;
  (void) va_arg(ap, int);
  (void) va_arg(ap, int);
  (void) va_arg(ap, long long);
  b = (char *) ap;
  va_end(ap);
  return b - a;
}

int main(void)
{
  struct two t = { (void *) 0x1000, 0x2000 }, s;
  char *p;
  if (sizeof(void *) != 4 || sizeof(long) != 4 || sizeof(size_t) != 4 || sizeof(ptrdiff_t) != 4) return 1;
  if (sizeof(long long) != 8 || sizeof(double) != 8 || sizeof(long double) != 8) return 2;
  if (sizeof(struct mix) != 24 || offsetof(struct mix, p) != 16) return 3;
  if (sum(10, 1, 2L, 3LL, 4.0, (void *) 5, 6, 7L, 8LL, 9.0, (void *) 10) != 55) return 4;
  s = swap(t);
  if ((uintptr_t) s.p != 0x2000 || (uintptr_t) s.l != 0x1000) return 5;
  /* int, int, long long: 4 + 4 + 8 bytes */
  if (slots(0, 1, 2, 3LL) != 16) return 6;
  p = malloc(1);
  if (!p || (uintptr_t) p & 15) return 7;
  if ((unsigned long long) (uintptr_t) p >> 32) return 8;
  printf("%zu %p %ld %lld\n", sizeof(void *), (void *) 0x1234, -5L, 1LL << 40);
  free(p);
  return 0;
}
