#include <stdio.h>
#include <stdlib.h>
int main(int argc, char** argv) {
  char* p = malloc(8);
  p[8 + argc - 1] = 1;
  puts("first");
  p[9 + argc - 1] = 2;
  puts("second");
  free(p);
  return 0;
}
