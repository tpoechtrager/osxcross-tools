#include <stdio.h>

int main(int argc, char **argv) {
  int a[4] = {1, 2, 3, 4};
  printf("before\n");
  volatile int i = 3 + argc;
  int v = a[i];
  (void)v;
  printf("after\n");
  return 0;
}
