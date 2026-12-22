#include <limits.h>
#include <stdio.h>

int main(int argc, char **argv) {
  int a = INT_MAX - 1 + argc;
  printf("before\n");
  int b = a + 1;
  printf("after %d\n", b);
  return 0;
}
