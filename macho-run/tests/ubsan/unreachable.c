#include <stdio.h>

int f(int x) {
  if (x > 0)
    return x;
  __builtin_unreachable();
}

int main(int argc, char **argv) {
  printf("before\n");
  printf("%d\n", f(1 - argc));
  return 0;
}
