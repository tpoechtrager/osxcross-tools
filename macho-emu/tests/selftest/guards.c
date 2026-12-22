/* A byte beyond the data segment (1.3 MB with the C library) and below the stack. */
#include <stdlib.h>
int main(int argc, char **argv)
{
  static char big[100];
  volatile char *p = big;
  (void) argv;
  return p[1 << (24 + argc * 0)] ? 0 : 0;
}
