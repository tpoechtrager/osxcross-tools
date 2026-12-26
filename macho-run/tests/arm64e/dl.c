/* dlopen, dlsym, dladdr and dlclose of dl-plugin.c, a dylib of the launch, and the callbacks for images. Exits with the
   number of the check that failed. argv[1]: "refused" when the plugin must not load. */
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(n, cond) \
  do { \
    if (!(cond)) { \
      printf("check %d failed\n", n); \
      exit(n); \
    } \
  } while (0)

extern int dep_apply(int (*fn)(int), int v);
extern int (*dep_pointer)(int);
extern int dep_data;
static int (**dep_address)(int) = &dep_pointer;
static int* data_address = &dep_data;

static int added, removed;

static void on_add(const struct mach_header* mh, intptr_t slide) {
  (void)slide;
  added += mh != 0;
}

static void on_remove(const struct mach_header* mh, intptr_t slide) {
  (void)slide;
  removed += mh != 0;
}

static int square(int x) {
  return x * x;
}

int main(int argc, char** argv) {
  char path[4096];
  uint32_t size = sizeof path;

  setvbuf(stdout, 0, _IONBF, 0);
  CHECK(1, dep_apply(square, 4) == 16 && dep_pointer(3) == 9 && (*dep_address)(2) == 6 && *data_address == 11);
  _NSGetExecutablePath(path, &size);
  strcpy(strrchr(path, '/') + 1, "plugin.dylib");
  _dyld_register_func_for_add_image(on_add);
  _dyld_register_func_for_remove_image(on_remove);
  int before = added;

  CHECK(2, before >= 2);
  void* h = dlopen(path, RTLD_NOW);

  if (argc > 1 && !strcmp(argv[1], "refused")) {
    CHECK(3, !h);
    puts(dlerror());
    return 0;
  }
  if (!h)
    puts(dlerror());
  CHECK(4, h && added == before + 1);
  int (*run)(int (*)(int), int) = (int (*)(int (*)(int), int))dlsym(h, "plugin_run");
  int* data = dlsym(h, "plugin_data");

  CHECK(5, run && data && *data == 21);
  CHECK(6, run(square, 5) == 26 + 300);
  size_t (*len)(const char*) = (size_t (*)(const char*))dlsym(RTLD_DEFAULT, "strlen");

  CHECK(7, len && len("abc") == 3 && len == strlen);
  CHECK(8, !dlsym(h, "no_such_symbol") && dlerror());
  Dl_info info;

  CHECK(9, dladdr((void*)run, &info) && !strcmp(info.dli_sname, "plugin_run"));
  CHECK(10, dladdr((void*)square, &info) && strstr(info.dli_fname, "dl"));
  CHECK(11, !dlclose(h) && removed == 0); /* it has a thread-local variable: it stays loaded, as on macOS */
  puts("done");
  return 0;
}
