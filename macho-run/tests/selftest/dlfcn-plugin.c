/* A dylib that dlfcn-main.c opens with dlopen (also built with -DSECOND as a second, different plugin, and
   with -DFLAT as a bundle with flat namespace lookups). Its initializer, a destructor that it registers with
   atexit (__cxa_atexit for C++ objects is the same list), a thread-local variable, a weak definition and a
   dependency of its own. */
#include <stdlib.h>
int dep_ready(void);
static int* fini_counter;
static int init_saw_dep = -1;
__attribute__((constructor)) static void init(void) { init_saw_dep = dep_ready(); }
static void fini(void) {
  if (fini_counter)
    ++*fini_counter;
}
void plugin_set_counter(int* c) {
  fini_counter = c;
  atexit(fini);
}
int plugin_init_saw_dep(void) { return init_saw_dep; }
#ifdef SECOND
int plugin_value(void) { return 2; }
#else
int plugin_value(void) { return 1; }
#endif
#ifndef NO_TLV
__thread int plugin_tlv = 5;
int plugin_tlv_next(void) { return ++plugin_tlv; }
#endif
/* The program defines the same weak symbol: dyld binds both to the definition of the program. */
__attribute__((weak)) int weak_shared = 7;
int* plugin_weak_shared(void) { return &weak_shared; }
#ifdef FLAT
int main_fn(void); /* defined by the program, found by a flat lookup */
int plugin_main_fn(void) { return main_fn(); }
#endif
