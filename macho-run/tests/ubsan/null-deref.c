#include <stdio.h>

struct S { int a; int b; };

int main(int argc, char **argv) {
  struct S *p = argc > 5 ? (struct S *)argv : 0;
  printf("before\n");
  int *q = &p->b;
  printf("%d\n", p->a);
  (void)q;
  return 0;
}
