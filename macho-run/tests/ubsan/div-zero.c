#include <limits.h>
#include <stdio.h>

int main(int argc, char **argv) {
  int z = argc - 1;
  printf("before\n");
  int a = 10 / z;
  int b = 10 % z;
  int c = INT_MIN / -argc;
  printf("after\n");
  (void)a; (void)b; (void)c;
  return 0;
}
