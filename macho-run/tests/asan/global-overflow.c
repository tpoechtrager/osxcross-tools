#include <stdio.h>
static int table[10];
int main(int argc, char** argv) {
  puts("before");
  table[10 + argc - 1] = 1;
  printf("%d\n", table[0]);
  return 0;
}
