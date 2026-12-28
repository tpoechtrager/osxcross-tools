/* dlopen, dlsym, dlclose, dlerror and dladdr; weak imports; the image list and its callbacks. The
   selftest builds the dylibs (dlfcn-*.c) and puts them where the comments say. The exit status is the number of
   the first check that failed. "dlfcn-main env" checks DYLD_LIBRARY_PATH (the selftest sets it to dl/envdir). */
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <ptrauth.h>
#include <stdio.h>
#include <string.h>

int weak_lib_value(void);                         /* libdlweak.dylib */
int weak_sym(void) __attribute__((weak_import));  /* missing from the libdlweak.dylib that runs */
int gone_fn(void) __attribute__((weak_import));   /* libdlgone.dylib, linked weakly and removed */

int main_global = 42;
int main_fn(void) { return 23; }
__attribute__((weak)) int weak_shared = 3;

static int added, removed;
static void on_add(const struct mach_header* mh, intptr_t slide) { (void)mh; (void)slide; added++; }
static void on_remove(const struct mach_header* mh, intptr_t slide) { (void)mh; (void)slide; removed++; }

static int ends_with(const char* s, const char* t) {
  size_t a = s ? strlen(s) : 0, b = strlen(t);
  return s && a >= b && strcmp(s + a - b, t) == 0;
}

#define CHECK(n, cond)                                                                              \
  do {                                                                                              \
    if (!(cond)) {                                                                                  \
      printf("check %d failed: %s\n", n, #cond);                                                    \
      return n;                                                                                     \
    }                                                                                               \
  } while (0)

static int env_mode(void) {
  /* DYLD_LIBRARY_PATH: a leaf name is found in its directories. */
  void* h = dlopen("libdlenv.dylib", RTLD_NOW);
  CHECK(80, h != 0);
  int (*v)(void) = (int (*)(void))dlsym(h, "plugin_value");
  CHECK(81, v && v() == 2);
  return 0;
}

int main(int argc, char** argv) {
  if (argc > 1 && strcmp(argv[1], "env") == 0)
    return env_mode();

#if defined(__i386__) || (defined(__arm__) && __ARM_ARCH >= 7)
  /* libSystem exports the compiler helpers of 32-bit code, also those that the C library itself does not call. */
  CHECK(4, dlsym(RTLD_DEFAULT, "__floatundisf") && dlsym(RTLD_DEFAULT, "__powidf2"));
#endif

  /* Weak imports, bound at launch. */
  CHECK(1, weak_lib_value() == 9);
  CHECK(2, weak_sym == 0);
  CHECK(3, gone_fn == 0);

  uint32_t n0 = _dyld_image_count();
  _dyld_register_func_for_add_image(on_add);
  _dyld_register_func_for_remove_image(on_remove);
  CHECK(5, added == (int)n0 && n0 >= 3);
  CHECK(6, _dyld_get_image_header(0) != 0 && _dyld_get_image_name(n0) == 0);

  /* Not loaded yet: RTLD_NOLOAD fails, and so does a missing file, with dyld's message. */
  CHECK(10, dlopen("@rpath/libdlplugin.dylib", RTLD_NOLOAD) == 0);
  CHECK(11, dlopen("dl-no-such-lib.dylib", RTLD_NOW) == 0);
  const char* e = dlerror();
  CHECK(12, e && strncmp(e, "dlopen(dl-no-such-lib.dylib, 0x0002): ", 38) == 0);
  CHECK(13, dlerror() == 0);

  /* @rpath: the first LC_RPATH of the program names no directory, the second @loader_path/sub. The plugin
     needs @rpath/libdldep.dylib (its own LC_RPATH @loader_path); the dependency is initialized first. */
  void* h = dlopen("@rpath/libdlplugin.dylib", RTLD_LAZY | RTLD_LOCAL);
  CHECK(20, h != 0);
  CHECK(21, _dyld_image_count() == n0 + 2 && added == (int)n0 + 2);
  int (*value)(void) = (int (*)(void))dlsym(h, "plugin_value");
  int (*saw_dep)(void) = (int (*)(void))dlsym(h, "plugin_init_saw_dep");
  CHECK(22, value && value() == 1 && saw_dep && saw_dep() == 1);
  /* dlsym of a handle searches the dependencies too. */
  CHECK(23, dlsym(h, "dep_ready") != 0);
  /* RTLD_LOCAL: RTLD_DEFAULT does not find it, and the message names the handle. */
  CHECK(24, dlsym(RTLD_DEFAULT, "plugin_value") == 0);
  e = dlerror();
  CHECK(25, e && strcmp(e, "dlsym(RTLD_DEFAULT, plugin_value): symbol not found") == 0);
  CHECK(26, dlsym(h, "no_such_symbol") == 0 && dlerror() != 0);

  /* The same image by another name, and RTLD_NOLOAD: the same handle, one more reference. Opened again without
     RTLD_LOCAL it becomes global. */
  void* h2 = dlopen("@executable_path/sub/libdlplugin.dylib", RTLD_NOW);
  CHECK(30, h2 == h);
  CHECK(31, dlopen("@rpath/libdlplugin.dylib", RTLD_NOLOAD) == h);
  CHECK(32, dlsym(RTLD_DEFAULT, "plugin_value") == (void*)value);
  CHECK(33, _dyld_image_count() == n0 + 2);

  /* RTLD_DEFAULT, RTLD_MAIN_ONLY, RTLD_SELF and RTLD_NEXT. */
  CHECK(40, dlsym(RTLD_DEFAULT, "main_global") == (void*)&main_global);
  CHECK(41, dlsym(RTLD_MAIN_ONLY, "main_fn") == (void*)main_fn);
  CHECK(42, dlsym(RTLD_MAIN_ONLY, "plugin_value") == 0);
  CHECK(43, dlsym(RTLD_SELF, "main_fn") == (void*)main_fn);
  CHECK(44, dlsym(RTLD_NEXT, "main_fn") == 0);
  CHECK(45, dlsym(RTLD_NEXT, "strlen") == (void*)strlen);
  CHECK(46, dlsym(dlopen(0, RTLD_NOW), "main_fn") == (void*)main_fn);

  /* dladdr: image, nearest symbol, the C names. */
  Dl_info info;
  CHECK(50, dladdr(ptrauth_strip((const char*)value, ptrauth_key_asia) + 1, &info) == 1);
  CHECK(51, ends_with(info.dli_fname, "/sub/libdlplugin.dylib"));
  CHECK(52, info.dli_sname && strcmp(info.dli_sname, "plugin_value") == 0 && info.dli_saddr == ptrauth_strip((void*)value, ptrauth_key_asia));
  CHECK(53, info.dli_fbase && *(const unsigned*)info.dli_fbase == ((sizeof(void*) == 8) ? 0xfeedfacfu : 0xfeedfaceu));
  CHECK(54, dladdr((void*)main_fn, &info) == 1 && info.dli_sname && strcmp(info.dli_sname, "main_fn") == 0);
  CHECK(55, dladdr((void*)printf, &info) == 1 && info.dli_fname && strstr(info.dli_fname, "libSystem"));
  CHECK(56, dladdr((void*)16, &info) == 0);

  /* The weak definition of the plugin is bound to the program's, the one loaded first. */
  int* (*weak_addr)(void) = (int* (*)(void))dlsym(h, "plugin_weak_shared");
  CHECK(60, weak_addr && weak_addr() == &weak_shared);

  /* Reference counts: two of three dlclose keep it; the last one runs the destructor, the callbacks and removes
     the plugin and its dependency. */
  int fini = 0;
  void (*set)(int*) = (void (*)(int*))dlsym(h, "plugin_set_counter");
  CHECK(70, set != 0);
  set(&fini);
  CHECK(71, dlclose(h) == 0 && dlclose(h) == 0 && fini == 0 && value() == 1);
  CHECK(72, dlclose(h) == 0 && fini == 1 && removed == 2);
  CHECK(73, _dyld_image_count() == n0);
  CHECK(74, dlopen("@rpath/libdlplugin.dylib", RTLD_NOLOAD) == 0);
  CHECK(75, dlclose(h) != 0 && dlerror() != 0);

  /* Another plugin, a bundle, in the space of the first one; it finds main_fn by a flat lookup. */
  void* h3 = dlopen("@rpath/libdlplugin2.dylib", RTLD_NOW);
  CHECK(76, h3 != 0);
  value = (int (*)(void))dlsym(h3, "plugin_value");
  int (*flat)(void) = (int (*)(void))dlsym(h3, "plugin_main_fn");
  CHECK(77, value && value() == 2 && flat && flat() == 23);
  /* A dylib whose dependency is missing: dlopen fails and loads nothing. */
  uint32_t n1 = _dyld_image_count();
  CHECK(78, dlopen("@rpath/libdlbroken.dylib", RTLD_NOW) == 0);
  e = dlerror();
  CHECK(79, e && strstr(e, "libdlmissing.dylib") && _dyld_image_count() == n1);
  printf("dlfcn: ok\n");
#ifndef NO_TLV
  /* A dylib with thread-local variables stays after dlclose, as on macOS, also after many rounds. */
  for (int i = 1; i <= 300; i++) {
    void* t = dlopen("@executable_path/sub/libdltlv.dylib", RTLD_NOW);
    int (*tlv)(void) = t ? (int (*)(void))dlsym(t, "tlv_next") : 0;
    int (*opened)(void) = t ? (int (*)(void))dlsym(t, "tlv_opened") : 0;
    CHECK(61, tlv && opened && tlv() == 5 + i && opened() == i && dlclose(t) == 0);
    CHECK(62, dlopen("@executable_path/sub/libdltlv.dylib", RTLD_NOLOAD) == t && dlclose(t) == 0);
  }
#endif

  return 0;
}
