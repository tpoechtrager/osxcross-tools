// The exit status of a program with a leak. LeakSanitizer changes a status of 0 in its replacement of _exit, which
// the C library calls at the end of exit. The options of each build are in TESTS.
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

__attribute__((noinline)) static void leak(void) {
  void* volatile p = malloc(1234);

  p = 0;
}

int main(void) {
#ifndef NO_LEAK
  leak();
#endif
  puts("end");
#if defined(EXIT_STATUS)
  exit(EXIT_STATUS);
#elif defined(CALL_UNDERSCORE_EXIT)
  fflush(stdout);
  _exit(0); // no check of LeakSanitizer
#endif
  return 0;
}
