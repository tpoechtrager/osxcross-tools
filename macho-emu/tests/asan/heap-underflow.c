#include <stdio.h>
#include <stdlib.h>
int main(int argc, char** argv) {
  int* p = malloc(8 * sizeof(int));
  puts("before");
  p[-argc] = 1;
  puts("after");
  free(p);
  return 0;
}
