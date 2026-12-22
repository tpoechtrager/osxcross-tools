#include <stdio.h>
#include <string.h>

__attribute__((nonnull)) int f(const char *s) { return s ? 1 : 0; }

int main(int argc, char **argv) {
  const char *p = argc > 5 ? "x" : 0;
  printf("before\n");
  printf("%d\n", f(p));
  return 0;
}
