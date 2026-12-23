// The dylibs of libc-preflight.c. With -DMISSING it needs a symbol of a dylib that is not there.
#include <stdlib.h>

#ifdef MISSING
extern int preflight_missing(void);
int preflight_broken(void) {
  return preflight_missing();
}
#elif defined(GONE)
int preflight_missing(void) {
  return 1;
}
#else
__attribute__((constructor)) static void init(void) {
  setenv("PREFLIGHT_RAN", "1", 1);
}
#endif
