/* Instructions and the ABI of 32-bit ARM: ARMv7 instructions that armv6 does not have, VFP, ARMv7k. */
//--- v6-ok.c
/* Instructions of ARMv6K and VFPv2. */
static long long m __attribute__((aligned(8)));
int main(void){int a,b;long long v;
__asm__ volatile("1: ldrex %0,[%1]\n strex %1,%0,[%2]\n clrex":"=&r"(a),"=&r"(b):"r"(&m));
__asm__ volatile("ldrexd %0,%H0,[%1]\n clrex":"=&r"(v):"r"(__builtin_assume_aligned(&m,8)));
__asm__ volatile("mcr p15,0,%0,c7,c10,5\n rev %0,%0\n uxtb %0,%0\n ssat %0,#8,%0":"+r"(a));
return 0;}
//--- v7-movw.c
/* An instruction that ARMv6K does not have. */
int main(void){__asm__ volatile (".long 0xe3000001":::"r0","r1");return 0;}
//--- v7-ubfx.c
/* An instruction that ARMv6K does not have. */
int main(void){__asm__ volatile (".long 0xe7e00051":::"r0","r1");return 0;}
//--- v7-dmb.c
/* An instruction that ARMv6K does not have. */
int main(void){__asm__ volatile (".long 0xf57ff05b":::"r0","r1");return 0;}
//--- v7-sdiv.c
/* An instruction that ARMv6K does not have. */
int main(void){__asm__ volatile (".long 0xe710f110":::"r0","r1");return 0;}
//--- v7-neon.c
/* An instruction that ARMv6K does not have. */
int main(void){__asm__ volatile (".long 0xf2000840":::"r0","r1");return 0;}
//--- v7-rbit.c
/* An instruction that ARMv6K does not have. */
int main(void){__asm__ volatile (".long 0xe6ff0f30":::"r0","r1");return 0;}
//--- v7-mls.c
/* An instruction that ARMv6K does not have. */
int main(void){__asm__ volatile (".long 0xe0600190":::"r0","r1");return 0;}
//--- v7-yield.c
/* Unicorn reports yield and wfe as invalid instructions. A loop may execute them any number of times. */
int main(void){
  for(unsigned i=0;i<3000000;i++)__asm__ volatile("yield\n wfe");
#ifdef __thumb__
  /* The 32-bit forms. */
  for(unsigned i=0;i<3000000;i++)__asm__ volatile("yield.w\n wfe.w");
  /* A hint after a halfword that looks like the first half of a 32-bit instruction. */
  for(unsigned i=0;i<1000;i++)__asm__ volatile("b 1f\n .short 0, 0xf000\n 1: yield");
#endif
  return 0;
}
//--- v7-yield-wide-undef.c
/* An undefined instruction after a 32-bit instruction whose second half reads as yield. */
static char data[4096];
int main(void)
{
#ifdef __thumb__
  register char *base __asm__("r0") = data;
  __asm__ volatile(".short 0xf8d0, 0xbf10\n .short 0xde00" :: "r"(base) : "r11", "memory"); /* ldr.w r11, [r0, #0xf10] */
#else
  __asm__ volatile(".long 0xe7f000f0");
#endif
  return data[0];
}
//--- v7-yield-undef.c
/* An undefined instruction right after a hint is still one, also in short time slices, which two threads get. */
#include <pthread.h>
#include <unistd.h>
static void *wait_for_ever(void *a){for(;;)pause();return a;}
int main(void)
{
  pthread_t t;
  if (pthread_create(&t, 0, wait_for_ever, 0)) return 1;
#ifdef __thumb__
  __asm__ volatile("yield\n .short 0xde00");
#else
  __asm__ volatile("yield\n .long 0xe7f000f0");
#endif
  return 0;
}
//--- vfp.c
#include <stdio.h>
int main(int argc, char **argv)
{
  volatile float a = 1.5f, b = 2.25f;
  volatile double c = 1e10;
  (void) argv;
  return (int) (a * b * 100 + c / 1e9) - 347;
}
//--- idiv.c
/* armv7k code divides with sdiv and udiv (Cortex-A7). */
int main (void)
{
  volatile int a = -100, b = 7;
  volatile unsigned c = 100, d = 7;
  return a / b == -14 && c / d == 14 ? 0 : 1;
}
//--- stack16.c
/* The stack pointer is 16 byte aligned at every call (AAPCS16, armv7k). */
#include <stdio.h>
#include <stdint.h>
static uintptr_t __attribute__ ((naked, noinline)) getsp (void)
{
  __asm__ ("mov r0, sp\n\tbx lr");
}
static int __attribute__ ((noinline)) deep (int n)
{
  if (n == 0)
    return getsp () & 15;
  return deep (n - 1) | (getsp () & 15);
}
int main (void)
{
  return deep (5) | (getsp () & 15) ? 1 : 0;
}
//--- unwind.c
/* DWARF unwinding: a forced unwind runs the cleanup handlers of two frames in order.
   Build with -fexceptions. */
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unwind.h>

static jmp_buf jb;
static int order[4], norder;

static void note (int *p)
{
  order[norder++] = *p;
}

static _Unwind_Reason_Code stop (int version, _Unwind_Action actions, _Unwind_Exception_Class cls,
                                 struct _Unwind_Exception *ex, struct _Unwind_Context *ctx, void *arg)
{
  if ((actions & _UA_END_OF_STACK) || _Unwind_GetCFA (ctx) > (uintptr_t) arg)
    longjmp (jb, 1);
  return _URC_NO_REASON;
}

static struct _Unwind_Exception exc;

static void __attribute__ ((noinline)) leaf (void *top)
{
  int c __attribute__ ((cleanup (note))) = 3;
  _Unwind_ForcedUnwind (&exc, stop, top);
  abort ();
}

static void __attribute__ ((noinline)) mid (void *top)
{
  int c __attribute__ ((cleanup (note))) = 2;
  leaf (top);
  abort ();
}

int main (void)
{
  int here;
  if (setjmp (jb) == 0)
    {
      mid (&here);
      abort ();
    }
  printf ("%d %d %d\n", norder, order[0], order[1]);
  return norder == 2 && order[0] == 3 && order[1] == 2 ? 0 : 1;
}
