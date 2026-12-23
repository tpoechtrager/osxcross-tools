// The floating point environment of a program at its constructors and at main: the default one, without exception
// flags. A dyld-linked program gets the initializers of the runtime first. The exit code is the number of the first
// check that fails.
#include <fenv.h>

static int ctor_excepts = -1, ctor_round = -1;

__attribute__((constructor)) static void at_start(void) {
  ctor_excepts = fetestexcept(FE_ALL_EXCEPT);
  ctor_round = fegetround();
}

int main(void) {
  if (ctor_excepts != 0)
    return 1;
  if (ctor_round != FE_TONEAREST)
    return 2;
  if (fetestexcept(FE_ALL_EXCEPT) != 0)
    return 3;
  return 0;
}
