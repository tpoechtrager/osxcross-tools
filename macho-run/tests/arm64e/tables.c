/* The initializers in __mod_init_func and the terminators in __mod_term_func (-DPLUGIN: the dylib that has them). With
   BREAK set, the first initializer or tables_break takes the signature from an entry, whose call must fault then. */
#include <dlfcn.h>
#include <ptrauth.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef void (*function)(void);

#ifdef PLUGIN
static void strip(function* p) {
  void* raw = ptrauth_strip(*(void**)p, ptrauth_key_asia);

  memcpy(p, &raw, sizeof raw);
}

__attribute__((constructor(2))) static void second(void) {
  write(1, "init 2\n", 7);
}

extern function inits[] __asm__("section$start$__DATA$__mod_init_func");

__attribute__((constructor(1))) static void first(void) {
  const char* b = getenv("BREAK");

  write(1, "init 1\n", 7);
  if (b && !strcmp(b, "init"))
    strip(&inits[1]);
}

static void end(void) {
  write(1, "term\n", 5);
}
__attribute__((used, section("__DATA,__mod_term_func,mod_term_funcs"))) static function terms[] = {end};

void tables_break(void) {
  strip(&terms[0]);
}
#else
int main(int argc, char** argv) {
  char path[4096];
  const char* b = getenv("BREAK");

  (void)argc;
  strcpy(path, argv[0]);
  strcpy(strrchr(path, '/') + 1, "tables.dylib");
  void* h = dlopen(path, RTLD_NOW);

  if (!h) {
    puts(dlerror());
    return 1;
  }
  if (b && !strcmp(b, "term"))
    ((function)dlsym(h, "tables_break"))();
  return dlclose(h) ? 2 : 0;
}
#endif
