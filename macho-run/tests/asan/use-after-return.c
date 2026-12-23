#include <stdio.h>
static int* leak(void) {
  int x[4] = {1, 2, 3, 4};
  int* volatile p = x;
  return p;
}
int main(void) {
  int* p = leak();
  puts("before");
  printf("%d\n", p[1]);
  return 0;
}
