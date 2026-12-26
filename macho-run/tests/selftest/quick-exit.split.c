//--- quick-exit.c
/* quick_exit runs the handlers of at_quick_exit in reverse order, without those of atexit and without a flush of stdio.
   The .expected file is the output on macOS 27. */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static void quick1(void) {
  write(1, "quick 1\n", 8);
}

static void quick2(void) {
  write(1, "quick 2\n", 8);
}

static void normal(void) {
  write(1, "atexit\n", 7);
}

int main(void) {
  atexit(normal);
  printf("%d", at_quick_exit(quick1));
  printf("%d\n", at_quick_exit(quick2));
  fflush(stdout);
  printf("not flushed\n");
  quick_exit(3);
}
//--- quick-exit.expected
00
quick 2
quick 1
