#include <stdio.h>
#include <string.h>

enum E { A, B, C };

int main(int argc, char **argv) {
  unsigned char raw = 5 + argc;
  printf("before\n");
  _Bool b;
  enum E e;
  memcpy(&b, &raw, 1);
  unsigned v = 7;
  memcpy(&e, &v, sizeof e);
  if (b) printf("b\n");
  printf("e=%d\n", e == C);
  return 0;
}
