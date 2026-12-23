/* The dylib that dl.c opens (-DDEP: the one that it is linked with). */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#ifdef DEP
int dep_apply(int (*fn)(int), int v) {
  return fn(v);
}

static int triple(int x) {
  return 3 * x;
}

int (*dep_pointer)(int) = triple;
int dep_data = 11;
#else
extern int dep_apply(int (*fn)(int), int v);
extern int (*dep_pointer)(int);
extern int host_value(int);

int plugin_data = 21;
static int initialized;

__attribute__((constructor)) static void start(void) {
  initialized = 1;
}

__attribute__((destructor)) static void stop(void) {
  write(1, "plugin stop\n", 12);
}

static void at_exit(void) {
  write(1, "plugin atexit\n", 14);
}

static int next(int x) {
  return x + 1;
}

int plugin_run(int (*fn)(int), int v) {
  static _Thread_local int calls = 1;

  if (calls++ == 1)
    atexit(at_exit);
  return initialized ? dep_apply(next, fn(v)) + dep_pointer(100) : -1;
}
#endif
