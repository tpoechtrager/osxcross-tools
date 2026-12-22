#include <stdio.h>
#include <stdlib.h>
static char* make(size_t n) { return malloc(n); }
int main(int argc, char** argv) {
  char* p = make(24);
  puts("before");
  p[24 + argc - 1] = 1;
  puts("after");
  free(p);
  return 0;
}
