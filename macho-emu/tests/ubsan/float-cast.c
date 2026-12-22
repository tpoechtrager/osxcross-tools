#include <stdio.h>

int main(int argc, char **argv) {
  double d = 1e30 * argc;
  printf("before\n");
  int i = (int)d;
  unsigned char c = (unsigned char)(d / 1e29 + 255);
  printf("after\n");
  (void)i; (void)c;
  return 0;
}
