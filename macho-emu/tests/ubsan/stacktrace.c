#include <limits.h>
#include <stdio.h>

__attribute__((noinline)) int inc(int a) { return a + 1; }

__attribute__((noinline)) int outer(int a) { return inc(a) * 2; }

int main(int argc, char **argv) {
  printf("before\n");
  printf("%d\n", outer(INT_MAX - 1 + argc));
  return 0;
}
