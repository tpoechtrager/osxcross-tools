/* dlopen of a dylib whose fixups fail half way (image.py damage-ordinal), then of another one, which gets the same
   address. No write for the first may reach the second. -DFIRST and -DSECOND: the dylibs. Exits with the number of the
   check that failed. */
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

#define N 200
#if defined(FIRST)
extern int dep_data;
extern int dep_apply(int (*fn)(int), int v);
static int one(int x) {
  return x;
}
#define F4 one, one, one, one
#define F40 F4, F4, F4, F4, F4, F4, F4, F4, F4, F4
int (*table[N])(int) = {F40, F40, F40, F40, F40};
int* data = &dep_data;
int (*apply)(int (*)(int), int) = dep_apply;
#elif defined(SECOND)
#define V4 1, 1, 1, 1
#define V40 V4, V4, V4, V4, V4, V4, V4, V4, V4, V4
long table[N + 40] = {V40, V40, V40, V40, V40, V40};
#else
extern int dep_data;

int main(int argc, char** argv) {
  char path[4096];

  (void)argc;
  if (dep_data != 11)
    return 1;
  strcpy(path, argv[0]);
  strcpy(strrchr(path, '/') + 1, "reload-first.dylib");
  if (dlopen(path, RTLD_NOW) || !strstr(dlerror(), "imports"))
    return 2;
  strcpy(strrchr(path, '/') + 1, "reload-second.dylib");
  void* h = dlopen(path, RTLD_NOW);
  long* t = h ? dlsym(h, "table") : 0;

  if (!t)
    return 3;
  for (int i = 0; i < N + 40; i++)
    if (t[i] != 1)
      return 4;
  puts("done");
  return 0;
}
#endif
