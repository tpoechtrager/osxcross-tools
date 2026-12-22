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
