#include <stdio.h>
#include <stdlib.h>
int main(int argc, char** argv) {
  puts("before");
  char* volatile p = malloc((size_t)1 << 62);
  printf("%p\n", (void*)p);
  return 0;
}
