/* sranddev(3): an unpredictable seed for rand. srandomdev is in libc.c. */
#include <stdlib.h>

void sranddev(void) {
  srand(arc4random());
}
