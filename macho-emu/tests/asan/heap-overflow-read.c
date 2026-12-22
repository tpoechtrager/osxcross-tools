#include <stdio.h>
#include <stdlib.h>
int main(int argc, char** argv) {
  char* p = malloc(16);
  p[0] = 'x';
  puts("before");
  char c = p[16 + argc - 1];
  printf("read %d\n", c);
  free(p);
  return 0;
}
