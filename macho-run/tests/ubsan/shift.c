#include <stdio.h>

int main(int argc, char **argv) {
  int n = 31 + argc;
  printf("before\n");
  int a = 1 << n;
  int b = -argc << 1;
  printf("after %d %d\n", a, b);
  return 0;
}
