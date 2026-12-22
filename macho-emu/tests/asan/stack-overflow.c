#include <stdio.h>
static int fill(int* a, int n) {
  int s = 0;
  for (int i = 0; i <= n; i++) {
    a[i] = i;
    s += a[i];
  }
  return s;
}
int main(void) {
  int a[8];
  puts("before");
  printf("%d\n", fill(a, 8));
  return 0;
}
