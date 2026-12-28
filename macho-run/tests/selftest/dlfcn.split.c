/* dlopen, dlsym, interposing, initializers, destructors and dlopen_preflight (dlfcn_check, preflight_check). */
//--- dlfcn-dep.c
/* A dependency of dlfcn-plugin.c (@rpath/libdldep.dylib): its initializer runs before the plugin's. Opened by
   dlfcn-interpose.c, it calls the strlen that libdlinterpose.dylib puts in place. */
#include <string.h>
static volatile int ready; /* volatile: else Clang runs the initializer at compile time */
__attribute__((constructor)) static void init(void) { ready = ready + 1; }
int dep_ready(void) { return ready; }
int dep_value(void) { return 17; }
int dep_strlen(const char* s) { return (int)strlen(s); }
//--- dlfcn-plugin.c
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
/* The program defines the same weak symbol: dyld binds both to the definition of the program. */
__attribute__((weak)) int weak_shared = 7;
int* plugin_weak_shared(void) { return &weak_shared; }
#ifdef FLAT
int main_fn(void); /* defined by the program, found by a flat lookup */
int plugin_main_fn(void) { return main_fn(); }
#endif
//--- dlfcn-tlv.c
/* libdltlv.dylib for dlfcn-main.c: a dylib with thread-local variables, which dlclose never unloads. */
__thread int lib_tlv = 5;
static int opened;
int tlv_next(void) { return ++lib_tlv; }
int tlv_opened(void) { return ++opened; }
//--- dlfcn-weak.c
/* For dlfcn-main.c: linked with -DWITH_SYM, run without it, so that the weak import of weak_sym is 0. Also the
   dylibs libdlgone.dylib (-DGONE) and libdlmissing.dylib, which stay in a directory where the programs do not
   look for them. */
int weak_lib_value(void) { return 9; }
#ifdef WITH_SYM
int weak_sym(void) { return 1; }
#endif
#ifdef GONE
int gone_fn(void) { return 1; }
#endif
//--- dlfcn-broken.c
/* libdlbroken.dylib for dlfcn-main.c: its dependency libdlmissing.dylib is not where the program looks. */
int broken_value(void) { return 3; }
//--- dlfcn-interpose.c
/* Interposing: libdlinterpose.dylib (dlfcn-interpose-lib.c, linked) replaces strlen in this program and in the
   dylibs it opens later. The exit status is the number of the first check that failed. */
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

int interposer_strlen(const char* s);

int main(void) {
  /* Through pointers: Clang would compute strlen of a constant itself. */
  size_t (*volatile len)(const char*) = strlen;
  const char* volatile s = "abcd";

  if (len(s) != 1004)
    return 1;
  if (interposer_strlen(s) != 4)
    return 2;
  void* h = dlopen("@rpath/libdldep.dylib", RTLD_NOW);
  int (*dep_strlen)(const char*) = h ? (int (*)(const char*))dlsym(h, "dep_strlen") : 0;
  if (!dep_strlen || dep_strlen("abc") != 1003)
    return 3;
  printf("dlfcn-interpose: ok\n");
  return 0;
}
//--- dlfcn-interpose-lib.c
/* libdlinterpose.dylib for dlfcn-interpose.c: replaces strlen in the other images (__DATA,__interpose). Its own
   call of strlen keeps the C library's. */
#include <string.h>
static size_t long_strlen(const char* s) { return strlen(s) + 1000; }
__attribute__((used)) static struct {
  const void* replacement;
  const void* replacee;
} interpose_strlen __attribute__((section("__DATA,__interpose"))) = {(const void*)long_strlen, (const void*)strlen};
int interposer_strlen(const char* s) { return (int)strlen(s); }
//--- dlfcn-init.c
/* An initializer that waits for a thread that calls dlsym, as macOS 26 allows it (dlfcn-init-lib.c). */
#include <dlfcn.h>
#include <stdio.h>
#include <unistd.h>

int main(void) {
  alarm(20); /* the threads would wait for each other */
  void* h = dlopen("@executable_path/sub/libdlinit.dylib", RTLD_NOW);
  int* ok = h ? (int*)dlsym(h, "init_ok") : 0;

  if (!ok) {
    puts(dlerror());
    return 1;
  }
  return *ok ? 0 : 2;
}
//--- dlfcn-init-lib.c
/* For dlfcn-init.c: the initializer waits for a thread of its own that uses dlsym and the other functions that run no
   code of an image. */
#include <dlfcn.h>
#include <pthread.h>
int init_ok;

static void* work(void* arg) {
  Dl_info info;
  void* h = dlopen("@executable_path/sub/libdlinit.dylib", RTLD_NOW | RTLD_NOLOAD);

  init_ok = dlsym(RTLD_DEFAULT, "printf") && dlsym(RTLD_DEFAULT, "no_such_function") == 0 && dlerror() &&
            dladdr((void*)&init_ok, &info) && h && dlsym(h, "init_ok") == &init_ok && dlclose(dlopen(0, RTLD_NOW)) == 0;
  return arg;
}

__attribute__((constructor)) static void init(void) {
  pthread_t t;

  if (pthread_create(&t, 0, work, 0) == 0)
    pthread_join(t, 0);
}
//--- dlfcn-many.c
/* dlopen and dlclose of the same dylib many times, with few descriptors for the loader (see dlfcn_check): it gives back
   the file of an unloaded image. */
#include <dlfcn.h>
#include <stdio.h>

int main(void) {
  for (int i = 0; i < 2000; i++) {
    void* h = dlopen("@executable_path/sub/libdldep.dylib", RTLD_NOW);

    if (!h || dlclose(h)) {
      printf("round %d: %s\n", i, dlerror());
      return 1;
    }
    if (dlopen("@executable_path/sub/libdlbroken.dylib", RTLD_NOW)) /* loaded, then unloaded: a dependency is missing */
      return 2;
  }
  return 0;
}
//--- cxa-exit.c
/* A destructor that a thread registers with __cxa_atexit while exit frees the list of destructors still runs.
   The library of cxa-exit-lib.c calls the program from that free. The destructor ends the program with 0. */
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>

extern int __cxa_atexit(void (*)(void*), void*, void*);
extern void* __dso_handle;
extern void (*volatile cxa_exit_hook)(void);

static volatile int freeing, registered;

static void late(void* a) {
  (void)a;
  _exit(0);
}

static void* register_late(void* a) {
  while (!freeing)
    usleep(1000);
  __cxa_atexit(late, 0, &__dso_handle);
  registered = 1;
  return a;
}

/* Runs on the thread in exit, inside free. The other thread may have to wait for that free to end. */
static void in_free(void) {
  freeing = 1;
  for (int i = 0; i < 200 && !registered; i++)
    usleep(1000);
}

static void first(void* a) {
  (void)a;
  cxa_exit_hook = in_free; /* the next free is that of the list */
}

/* Registered before the list is, so it runs after it: the registration ends before exit goes on. */
static void wait_registered(void) {
  for (int i = 0; i < 2000 && !registered; i++)
    usleep(1000);
}

int main(void) {
  pthread_t t;

  atexit(wait_registered);
  __cxa_atexit(first, 0, &__dso_handle);
  if (pthread_create(&t, 0, register_late, 0))
    return 2;
  exit(1);
}
//--- cxa-exit-lib.c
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
//--- libc-preflight.c
// dlopen_preflight: true for what dlopen could load, without running initializers or keeping anything loaded. The
// directory of the dylibs is that of the program. The exit code is the number of the first check that fails.
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

int main(int argc, char** argv) {
  char path[1024], *slash;
  uint32_t size = sizeof path, images;

  strlcpy(path, argv[0], sizeof path);
  slash = strrchr(path, '/');
  CHECK(slash && (size_t)(slash - path) < sizeof path - 64);
  images = _dyld_image_count();
  strcpy(slash + 1, "libpreflight.dylib");
  CHECK(dlopen_preflight(path));
  CHECK(_dyld_image_count() == images);
  CHECK(!dlopen_preflight("/nonexistent/lib.dylib"));
  CHECK(dlerror() != 0);
  CHECK(!dlopen_preflight(argv[0] + strlen(argv[0]))); // ""
  strcpy(slash + 1, "libpreflight-broken.dylib");  // its dependency does not exist
  CHECK(!dlopen_preflight(path));
  CHECK(_dyld_image_count() == images);
  CHECK(dlopen_preflight("/usr/lib/libSystem.B.dylib"));
  // Now the initializer runs, once.
  strcpy(slash + 1, "libpreflight.dylib");
  CHECK(!getenv("PREFLIGHT_RAN"));
  void* h = dlopen(path, RTLD_NOW);
  CHECK(h && getenv("PREFLIGHT_RAN"));
  CHECK(dlopen_preflight(path));
  CHECK(_dyld_image_count() == images + 1);
  CHECK(dlclose(h) == 0);
  return 0;
}
//--- libc-preflight-lib.c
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
//--- dyld-queries.c
/* The dyld and crt functions that AddressSanitizer uses: _NSGetArgc, _NSGetArgv, _NSGetProgname,
   _NSGetMachExecuteHeader, getsectiondata, getsegmentdata, _dyld_get_image_slide; the header of dyld and the
   missing shared cache (MRUN_ONLY: only in the emulator; macOS has a cache and its dyld header is in it).
   The exit status is the number of the first check that failed. */
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/getsect.h>
#include <mach-o/loader.h>
#include <ptrauth.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* <crt_externs.h>, which the old iOS SDKs do not have */
extern int* _NSGetArgc(void);
extern char*** _NSGetArgv(void);
extern char** _NSGetProgname(void);
extern const void* _NSGetMachExecuteHeader(void);
extern intptr_t _dyld_get_image_slide(const struct mach_header* mh);

#ifdef __LP64__
typedef struct mach_header_64 header_t;
#else
typedef struct mach_header header_t;
#endif

int marker = 42;

int main(int argc, char** argv) {
  if (*_NSGetArgc() != argc || *_NSGetArgv() != argv || strcmp(*_NSGetProgname(), "dyld-queries"))
    return 1;

  const header_t* mh = (const header_t*)_dyld_get_image_header(0);
  if ((const void*)_NSGetMachExecuteHeader() != mh || mh->filetype != MH_EXECUTE)
    return 2;
  if (_dyld_get_image_slide((const void*)mh) != _dyld_get_image_vmaddr_slide(0))
    return 3;

  unsigned long size = 0;
  uint8_t* text = getsectiondata(mh, "__TEXT", "__text", &size);
  if (!text || (uintptr_t)ptrauth_strip((void*)main, ptrauth_key_asia) < (uintptr_t)text ||
      (uintptr_t)ptrauth_strip((void*)main, ptrauth_key_asia) >= (uintptr_t)text + size)
    return 4;
  uint8_t* data = getsectiondata(mh, "__DATA", "__data", &size);
  if (!data || (uintptr_t)&marker < (uintptr_t)data || (uintptr_t)&marker >= (uintptr_t)data + size)
    return 5;
  if (getsectiondata(mh, "__TEXT", "__nosuch", &size))
    return 6;
  uint8_t* seg = getsegmentdata(mh, "__TEXT", &size);
  if (seg != (uint8_t*)mh || !size)
    return 7;

#ifdef MRUN_ONLY
  /* Through dlsym: the stubs of old SDKs do not list these. */
  const void* (*dyld_header)(void) = (const void* (*)(void))dlsym(RTLD_DEFAULT, "_dyld_get_dyld_header");
  bool (*cache_uuid)(unsigned char*) = (bool (*)(unsigned char*))dlsym(RTLD_DEFAULT, "_dyld_get_shared_cache_uuid");
  const void* (*cache_range)(size_t*) = (const void* (*)(size_t*))dlsym(RTLD_DEFAULT, "_dyld_get_shared_cache_range");
  int (*iterate_text)(const unsigned char*, void*) =
      (int (*)(const unsigned char*, void*))dlsym(RTLD_DEFAULT, "dyld_shared_cache_iterate_text");
  if (!dyld_header || !cache_uuid || !cache_range || !iterate_text)
    return 8;

  /* dyld: a mach header of type MH_DYLINKER with one __TEXT segment over its page. */
  const header_t* dh = (const header_t*)dyld_header();
  if (!dh || dh->filetype != MH_DYLINKER || dh->cputype != mh->cputype || _dyld_get_image_slide((const void*)dh))
    return 9;
  if (getsegmentdata(dh, "__TEXT", &size) != (uint8_t*)dh || !size)
    return 10;

  unsigned char uuid[16];
  size_t len = 1;
  /* No cache, but _dyld_get_shared_cache_range gives a header (libc/system/bsd-compat.c). AddressSanitizer takes
     [start, start + len - 1] as a range, so the length must not be 0. */
  if (cache_uuid(uuid) || !cache_range(&len) || !len)
    return 11;
  if (iterate_text(uuid, 0) != -1)
    return 12;
#endif
  printf("dyld-queries: ok\n");
  return 0;
}
//--- dyld-symlink-lib.c
/* libdlsymlink.dylib, next to the program that dyld-symlink.c starts through a link. */
int symlink_lib(void) { return 7; }
//--- dyld-symlink.c
/* Started through a symbolic link in another directory: dyld finds the dylib next to the target of the link and
   reports the real paths of the images, while _NSGetExecutablePath keeps the link. The exit status is the check
   that failed. The argument is a link to the dylib. */
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
int symlink_lib(void);
static int ends(const char *s, const char *end) {
  size_t n = strlen(s), k = strlen(end);
  return s[0] == '/' && n >= k && !strcmp(s + n - k, end);
}
#define CHECK(n, x) if (!(x)) return n
int main(int argc, char **argv) {
  char path[4096];
  uint32_t size = sizeof path;
  Dl_info info;
  CHECK(1, symlink_lib() == 7);
  void *lib = dlopen(argv[argc - 1], RTLD_NOW);
  CHECK(2, lib && dlsym(lib, "symlink_lib") == (void *)symlink_lib);
  CHECK(3, chdir("/") == 0 && _NSGetExecutablePath(path, &size) == 0);
  CHECK(4, ends(path, "/slink/dyld-symlink") && !strstr(path, "/./"));
  CHECK(5, ends(_dyld_get_image_name(0), "/sreal/dyld-symlink"));
  CHECK(6, dladdr((void *)symlink_lib, &info) && ends(info.dli_fname, "/sreal/libdlsymlink.dylib"));
  return 0;
}
