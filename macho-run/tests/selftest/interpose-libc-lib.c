/* libinterposelibc.dylib for interpose-libc.c: replaces malloc, calloc, realloc, free and malloc_size with blocks that
   carry a mark before the address, memmove with a counter and _exit with one that adds to the status.
   Its own calls of malloc and free reach the C library's. */
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MARK 0x6d61726b6d61726bull

static int foreign, inside, reentered;

static void* mark(char* p) {
  if (!p)
    return 0;
  *(unsigned long long*)p = MARK;
  return p + 16;
}

static void* my_malloc(size_t n) {
  reentered += inside;
  return mark(malloc(n + 16));
}

static void* my_calloc(size_t n, size_t size) {
  void* p = my_malloc(n * size);
  if (p)
    memset(p, 0, n * size);
  return p;
}

int lib_owned(const void* p) { return p && *(const unsigned long long*)((const char*)p - 16) == MARK; }

static void my_free(void* p) {
  if (!p)
    return;
  if (!lib_owned(p)) {
    foreign++; /* a block of the C library's own malloc: a call that interposing did not reach */
    return;
  }
  *(unsigned long long*)((char*)p - 16) = 0;
  free((char*)p - 16);
}

static void* my_realloc(void* p, size_t n) {
  if (!p)
    return my_malloc(n);
  if (!lib_owned(p)) {
    foreign++;
    return 0;
  }
  return mark(realloc((char*)p - 16, n + 16));
}

#ifdef __APPLE__
#include <malloc/malloc.h>
#endif

static size_t my_malloc_size(const void* p) {
  return lib_owned(p) ? malloc_size((const char*)p - 16) - 16 : malloc_size(p);
}

static int memmoves;

static void* my_memmove(void* d, const void* s, size_t n) {
  memmoves++;
  return memmove(d, s, n);
}

static int exit_add;

static void my_exit(int status) {
  _exit(status + exit_add);
}

void lib_exit_add(int n) { exit_add = n; }
int lib_foreign(void) { return foreign; }
int lib_memmoves(void) { return memmoves; }

/* The number of calls of malloc from a dlsym that finds its symbol and from dladdr; plus 1 when dlerror then
   has no message for a failed dlsym. AddressSanitizer calls dlsym while it initializes itself, and its malloc
   waits for that to end. As on macOS 26, only the first failure of a thread may allocate (the dlerror buffer). */
int lib_dlfcn_mallocs(void) {
  Dl_info info;
  inside = 1;
  void* p = dlsym(RTLD_DEFAULT, "free");
  dladdr((void*)my_malloc, &info);
  inside = 0;
  void* q = dlsym(RTLD_DEFAULT, "no_such_symbol");
  const char* e = dlerror();
  return reentered + (p == 0) + (q != 0) + (e == 0);
}

/* dlsym gives the interposer the replacement, also for RTLD_NEXT and the handle of the C library (as macOS 26
   does): 1, 2, 3 when one of them does not. */
int lib_dlsym(void) {
  if (dlsym(RTLD_DEFAULT, "malloc") != (void*)my_malloc)
    return 1;
  if (dlsym(RTLD_NEXT, "malloc") != (void*)my_malloc)
    return 2;
  void* h = dlopen("/usr/lib/libSystem.B.dylib", RTLD_NOLOAD);
  if (!h || dlsym(h, "malloc") != (void*)my_malloc)
    return 3;
  return 0;
}

__attribute__((used)) static struct {
  const void* replacement;
  const void* replacee;
} interpose[] __attribute__((section("__DATA,__interpose"))) = {
    {(const void*)my_malloc, (const void*)malloc},
    {(const void*)my_calloc, (const void*)calloc},
    {(const void*)my_realloc, (const void*)realloc},
    {(const void*)my_free, (const void*)free},
    {(const void*)my_malloc_size, (const void*)malloc_size},
    {(const void*)my_memmove, (const void*)memmove},
    {(const void*)my_exit, (const void*)_exit},
};
