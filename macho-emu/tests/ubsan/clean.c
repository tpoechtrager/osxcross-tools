#include <stdio.h>

int main(int argc, char **argv) {
  int a[4] = {1, 2, 3, 4};
  int i = argc + 1;
  printf("%d %d\n", a[i], 100 / i);
  return 0;
}
