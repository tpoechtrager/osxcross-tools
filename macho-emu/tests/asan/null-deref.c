#include <stdio.h>
int main(void) {
  int* volatile p = 0;
  puts("before");
  printf("%d\n", *p);
  return 0;
}
