#include <stdio.h>
#include <stdlib.h>
static int* make(void) { return malloc(4 * sizeof(int)); }
static void drop(int* p) { free(p); }
int main(void) {
  int* p = make();
  p[0] = 5;
  drop(p);
  puts("before");
  printf("%d\n", p[0]);
  return 0;
}
