#include <stdio.h>
#include <stdlib.h>
int main(void) {
  char buf[16];
  char* volatile p = buf;
  puts("before");
  free(p);
  return 0;
}
