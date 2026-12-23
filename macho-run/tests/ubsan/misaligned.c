#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
  char *buf = malloc(16);
  buf[0] = 0;
  printf("before\n");
  int *p = (int *)(buf + argc);
  int v = *p;
  printf("after %d\n", v);
  free(buf);
  return 0;
}
