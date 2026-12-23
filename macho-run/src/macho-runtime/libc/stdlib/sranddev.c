/* sranddev(3): an unpredictable seed for rand. srandomdev is in posix-misc.c. */
#include <stdlib.h>

void sranddev(void) {
  srand(arc4random());
}
