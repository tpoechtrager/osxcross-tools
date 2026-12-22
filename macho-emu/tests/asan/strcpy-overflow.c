#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
  char* p = malloc(8);
  const char* volatile s = "this does not fit";
  puts("before");
  strcpy(p, s);
  puts("after");
  free(p);
  return 0;
}
