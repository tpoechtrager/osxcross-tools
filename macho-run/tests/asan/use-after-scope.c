#include <stdio.h>
int main(void) {
  int* volatile p;
  {
    int x[4] = {1, 2, 3, 4};
    p = x;
  }
  puts("before");
  printf("%d\n", p[2]);
  return 0;
}
