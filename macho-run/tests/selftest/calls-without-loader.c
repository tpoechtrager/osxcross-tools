// The calls of the C library that native x86_64 programs with real threads make without the loader. tests/selftest.sh
// counts those in the --trace of this program.
#include <setjmp.h>
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>

int main(void) {
  volatile int jumps = 0;
  sigjmp_buf b;
  char numbers[1 << 12];
  int r = 0;

  while (jumps < 1000) {
    if (sigsetjmp(b, 1) == 0)
      siglongjmp(b, 1);
    jumps++;
  }

  for (int i = 0; i < 1000; i++)
    r |= getpid() == 0;
  // 4 MB: four times a new seed.
  for (int i = 0; i < 1024; i++)
    arc4random_buf(numbers, sizeof numbers);

  // These need it: the first jump changes the mask.
  if (sigsetjmp(b, 1) == 0) {
    sigset_t m = 1 << (SIGUSR1 - 1);
    sigprocmask(SIG_SETMASK, &m, NULL);
    siglongjmp(b, 1);
  }
  return r;
}
