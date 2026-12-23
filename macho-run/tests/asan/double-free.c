#include <stdio.h>
#include <stdlib.h>
int main(void) {
  char* p = malloc(32);
  free(p);
  puts("before");
  free(p);
  return 0;
}
