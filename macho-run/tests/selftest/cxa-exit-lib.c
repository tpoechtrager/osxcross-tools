/* For cxa-exit.c: replaces free, so that the program learns when exit frees the list of destructors. */
#include <stdlib.h>

void (*volatile cxa_exit_hook)(void);

static void my_free(void* p) {
  void (*hook)(void) = cxa_exit_hook;

  if (hook) {
    cxa_exit_hook = 0;
    hook();
  }
  free(p);
}

__attribute__((used)) static struct {
  const void* replacement;
  const void* replacee;
} interpose[] __attribute__((section("__DATA,__interpose"))) = {{(const void*)my_free, (const void*)free}};
