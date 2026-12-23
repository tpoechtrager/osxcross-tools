/* Pointers to an imported array with a positive and a negative addend (-DLIB: the array). argv[1]: a number of bytes that
   every pointer without a signature is off by, for a program whose binds image.py has changed. */
#include <stdio.h>
#include <stdlib.h>

#ifdef LIB
long values[8] = {0, 1, 2, 3, 4, 5, 6, 7};

long* where(void) {
  return values;
}
#else
extern long values[8];
extern long missing[8] __attribute__((weak_import));
extern long* where(void);

static long* volatile plus = &values[3];
static long* volatile minus = &values[-2];
static long* volatile none = &missing[0];

int main(int argc, char** argv) {
  long off = argc > 1 ? atol(argv[1]) : 0;
  char* v = (char*)where();

  if ((char*)plus != v + 24 + off)
    return 1;
  if ((char*)minus != v - 16 + off)
    return 2;
  if (none)
    return 3;
  return 0;
}
#endif
