#include <stdio.h>
#include <stdlib.h>
// The output that is still in the buffer of stdout (a file or pipe) when the program aborts is written, as on macOS.
int main(void) {
  puts("before abort");
  abort();
}
