/* Programs that load dylibs: their own, re-exports, the old format and those of /usr/lib. */
//--- dylib-lib.c
/* A dylib for the self test: an initializer, a pointer table (rebased with the slide of the image),
   a data pointer and an import from libSystem (bound). */
#include <string.h>
static int init_val;
static void init(void) __attribute__((constructor));
static void init(void) { init_val = 40; }
int lib_add(int a, int b) { return a + b; }
int lib_val(void) { return init_val; }
static int (*table[])(int, int) = { lib_add };
static const char *const names[] = { "dylib", "names" };
int lib_call(int i, int a, int b) { return table[i](a, b); }
int lib_len(int i) { return (int) strlen(names[i]); }
//--- dylib-main.c
int lib_val(void);
int lib_call(int, int, int);
int lib_len(int);
int main(void) { return lib_call(0, lib_val(), 2) == 42 && lib_len(0) == 5 && lib_len(1) == 5 ? 0 : 1; }
//--- reexport-dep.c
/* libreexdep.dylib: the dylib whose symbol libreex.dylib re-exports (reexport-lib.c). */
int dep_value(void) { return 17; }
//--- reexport-lib.c
/* libreex.dylib re-exports dep_value of libreexdep.dylib with -reexported_symbols_list: its export trie has a
   re-export entry (EXPORT_SYMBOL_FLAGS_REEXPORT) instead of an address. */
int reexport_own(void) { return 3; }
//--- reexport-main.c
/* A program that imports dep_value from libreex.dylib, which re-exports it from libreexdep.dylib. */
int dep_value(void);
int reexport_own(void);
int main(void) { return dep_value() == 17 && reexport_own() == 3 ? 0 : 1; }
//--- classic-dylib.c
/* A dylib in the format of macOS before 10.6 (no LC_DYLD_INFO), which the loader slides: local relocations, a
   lazy pointer, and a non-lazy pointer to a variable of the dylib itself (INDIRECT_SYMBOL_LOCAL, which no local
   relocation covers). Built three times: -DDATA and -DCODE are the two units of the dylib (the variable must be
   in another unit, else Clang addresses it directly), -DMAIN the program. Exit status 0 when all values are right. */
#if defined(DATA)
int classic_value = 5;
#elif defined(CODE)
#include <string.h>
extern int classic_value;
static const char *names[] = {"zero", "one"};
int *classic_ptr(void) { return &classic_value; }
const char *classic_name(int i) { return names[i]; }
size_t classic_len(const char *s) { return strlen(s); }
#else
#include <stdio.h>
#include <string.h>
extern int *classic_ptr(void);
extern const char *classic_name(int);
extern size_t classic_len(const char *);
int main(void)
{
  printf("%d %s %s\n", *classic_ptr(), classic_name(0), classic_name(1));
  if (*classic_ptr() != 5)
    return 1;
  if (strcmp(classic_name(1), "one") || classic_len("abc") != 3)
    return 2;
  return 0;
}
#endif
//--- dyn-resolv.c
// A program that imports libresolv (/usr/lib/libresolv.9.dylib, built into the runtime directory).
extern int res_9_ninit(void *);
extern int res_9_getservers(void *, void *, int);
extern void res_9_ndestroy(void *);

int main(void) {
  char state[1024] = {0};
  if (res_9_ninit(state) != -1)
    return 1;
  if (res_9_getservers(state, 0, 0) != 0)
    return 2;
  res_9_ndestroy(state);
  return 0;
}
//--- dyn-util.c
// A program that links libutil (libuv does): it must load. The functions are in libSystem and tested in
// pty.c.
#include <util.h>
#include <termios.h>

int main(void) {
  int m, s;

  if (openpty(&m, &s, 0, 0, 0) == 0) {
    login_tty(s);
  }
  return 0;
}
//--- dyn-xar.c
// A program that imports libxar (/usr/lib/libxar.1.dylib, built into the runtime directory, as ld-classic of the Command
// Line Tools does). No archive can be opened: xar_open returns a null pointer.
extern void* xar_open(const char*, int);
extern int xar_close(void*);

int main(void) {
  if (xar_open("/nonexistent.xar", 0) != 0)
    return 1;
  if (xar_close(0) != -1)
    return 2;
  return 0;
}
//--- framework-standins.c
// A program that links SystemConfiguration and CoreServices, as curl for macOS does, loads and runs. The proxy
// settings are asked for and released only.
#include <stddef.h>

extern const void* SCDynamicStoreCopyProxies(const void* store);
extern void CFRelease(const void* object);

int main(void) {
  const void* proxies = SCDynamicStoreCopyProxies(NULL);
  if (proxies)
    CFRelease(proxies);
  return 0;
}
