/* The buffering of stdout and the order of its output with write and stderr. The harness runs this program once
   with a pipe and once with a terminal, and with an input that ends at once. A pipe gets "12E3one two\nthree45P"
   (stdout is written out at fflush and at exit), a terminal "1one two\n2E3three4P5" (stdout is written out at each
   newline, and before the program reads from the terminal). Standard error is not buffered. */
#include <stdio.h>
#include <unistd.h>

int main(void) {
  char line[8];

  printf("one");
  write(1, "1", 1);
  printf(" two\n");
  write(1, "2", 1);
  printf("three");
  fputs("E", stderr);
  write(1, "3", 1);
  fflush(stdout);
  write(1, "4", 1);
  printf("P");
  fgets(line, sizeof line, stdin);
  write(1, "5", 1);
  return 0;
}
