/* Exit statuses of programs that return, abort or fault. */
//--- wrong.c
int main(void) { return 1; }
//--- exit0.c
#include <stdlib.h>
int main(void) { exit(0); }
//--- exit3.c
#include <stdlib.h>
int main(void) { exit(3); }
//--- retmain.c
int main(void) { return 5; }
//--- abort.c
#include <stdlib.h>
int main(void) { abort(); }
//--- abort-flush.c
#include <stdio.h>
#include <stdlib.h>
// The output that is still in the buffer of stdout (a file or pipe) when the program aborts is written, as on macOS.
int main(void) {
  puts("before abort");
  abort();
}
//--- abort-flush.expected
before abort
//--- loop.c
int main(void) { for (;;) __asm__ volatile (""); }
//--- stackoverflow.c
static int rec(int n) { volatile char buf[256]; buf[0] = (char) n; return rec(n + 1) + buf[0]; }
int main(void) { return rec(0); }
//--- guards.c
/* A byte beyond the data segment (1.3 MB with the C library) and below the stack. */
#include <stdlib.h>
int main(int argc, char **argv)
{
  static char big[100];
  volatile char *p = big;
  (void) argv;
  return p[1 << (24 + argc * 0)] ? 0 : 0;
}
//--- nullread.c
int main(int argc, char **argv) { volatile int *p = 0; (void) argv; return *p + argc - 1; }
//--- nullwrite.c
int main(void) { *(volatile int *) 0 = 1; return 0; }
//--- jump0.c
int main(void) { void (*volatile f)(void) = 0; f(); return 0; }
//--- writetext.c
#include <ptrauth.h>
int main(void) { *(volatile int *) ptrauth_strip((void *) main, ptrauth_key_asia) = 0; return 0; }
//--- undef.c
/* Undefined instruction with r0 = 0: must not look like success. */
int main(void)
{
#ifdef __thumb__
  __asm__ volatile ("movs r0, #0\n\t.short 0xde00");
#else
  __asm__ volatile ("mov r0, #0\n\t.long 0xe7f000f0");
#endif
  return 0;
}
//--- bkpt.c
int main(void) { __asm__ volatile ("bkpt #0"); return 0; }
//--- a64-undef.c
/* Undefined instruction (udf #0, all zero bits) with x0 = 0: must not look like success. */
int main(void)
{
  __asm__ volatile ("mov x0, #0\n\t.long 0x00000000");
  return 0;
}
//--- a64-bkpt.c
int main(void) { __asm__ volatile ("brk #0"); return 0; }
//--- x86-undef.c
/* An undefined instruction (ud2): the loader stops the program with status 111. */
int main(void) { __asm__ volatile("ud2"); return 0; }
//--- x86-bkpt.c
/* int3: a CPU exception that is neither undefined nor a memory fault, status 121. */
int main(void) { __asm__ volatile("int3"); return 0; }
//--- x86-div0.c
/* Integer division by zero (#DE), status 121 (selftest.sh passes one argument: argc is 2). */
int main(int argc, char **argv)
{
  volatile int z = argc - 2;
  return 10 / z;
}
