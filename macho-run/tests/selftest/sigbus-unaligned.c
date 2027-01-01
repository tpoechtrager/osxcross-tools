// An unaligned load-acquire of arm64 behind the end of a mapped file: the program gets SIGBUS with the address. A CPU
// without LSE2 faults on the alignment first, and the native helper emulates the access.
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

static sigjmp_buf out;
static void *volatile at;

static void handler(int sig, siginfo_t *si, void *uc) {
  (void)sig;
  (void)uc;
  at = si->si_addr;
  siglongjmp(out, 1);
}

int main(void) {
  const size_t page = (size_t)getpagesize();
  char path[] = "/tmp/sigbus-unaligned.XXXXXX";
  int fd = mkstemp(path);
  if (fd < 0 || unlink(path) || ftruncate(fd, (off_t)page))
    return 2;
  char *p = mmap(0, 2 * page, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (p == MAP_FAILED)
    return 2;
  struct sigaction sa = {0};
  sa.sa_sigaction = handler;
  sa.sa_flags = SA_SIGINFO;
  sigaction(SIGBUS, &sa, 0);
  sigaction(SIGSEGV, &sa, 0);

  for (int i = 0; i < 3; i++) {
    char *q = p + page + 4;
    unsigned long v;
    if (!sigsetjmp(out, 1)) {
      __asm__ volatile("ldar %0, [%1]" : "=r"(v) : "r"(q) : "memory");
      printf("sigbus-unaligned: read %#lx behind the end\n", v);
      return 1;
    }
    if (at != q) {
      printf("sigbus-unaligned: fault at %p, not %p\n", at, (void *)q);
      return 1;
    }
  }
  puts("sigbus-unaligned: ok");
  return 0;
}
