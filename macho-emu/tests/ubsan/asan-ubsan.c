#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
  int a = INT_MAX - 1 + argc;
  printf("before\n");
  int b = a + 1;
  printf("%d\n", b);
  char *p = malloc(8);
  char c = p[8 + argc - 1];
  printf("not reached %d\n", c);
  return 0;
}
