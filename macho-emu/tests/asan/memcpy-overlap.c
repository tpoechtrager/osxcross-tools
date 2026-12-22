#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char** argv) {
  char* p = malloc(64);
  memset(p, 'a', 64);
  puts("before");
  memcpy(p + 8, p, 32);
  puts("after");
  free(p);
  return 0;
}
