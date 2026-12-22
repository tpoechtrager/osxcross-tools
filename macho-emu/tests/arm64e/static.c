/* A static program with pointers for the chains of __thread_starts. */
#include <stdio.h>

static int add(int x) {
  return x + 1;
}

static int (*volatile fn)(int) = add;
static int value = 5;
static int* volatile data = &value;

int main(void) {
  return fn(*data) == 6 ? puts("done"), 0 : 1;
}
