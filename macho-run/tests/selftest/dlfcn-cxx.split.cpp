/* C++ weak definitions across dylibs (dlfcn_check). */
//--- dlfcn-cxx.cpp
// Weak definitions across images, as dyld coalesces them: the static of an inline function, a static member of a
// template and the replacement of operator new by the program. libdlcxx.dylib (dlfcn-cxx-lib.cpp) is linked
// and also opened again with dlopen as libdlcxx2.dylib (a copy with another install name). The exit status is the
// number of the first check that failed.
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <new>
#include "dlfcn-cxx.h"

static int news;
void* operator new(std::size_t n) {
  news++;
  void* p = std::malloc(n ? n : 1);
  if (!p)
    throw std::bad_alloc();
  return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

int* lib_counter();
int* lib_template();
int* lib_new();

#define CHECK(n, cond)                                                                              \
  do {                                                                                              \
    if (!(cond)) {                                                                                  \
      std::printf("check %d failed: %s\n", n, #cond);                                               \
      return n;                                                                                     \
    }                                                                                               \
  } while (0)

int main() {
  CHECK(1, lib_counter() == &shared_counter());
  CHECK(2, lib_template() == &Holder<int>::value);
  int before = news;
  int* p = lib_new();
  CHECK(3, news == before + 1 && *p == 5);
  delete p;

  void* h = dlopen("@loader_path/libdlcxx2.dylib", RTLD_NOW);
  CHECK(10, h != 0);
  auto counter = (int* (*)())dlsym(h, "_Z11lib_counterv");
  auto tmpl = (int* (*)())dlsym(h, "_Z12lib_templatev");
  auto mk = (int* (*)())dlsym(h, "_Z7lib_newv");
  CHECK(11, counter && tmpl && mk);
  CHECK(12, counter() == &shared_counter() && tmpl() == &Holder<int>::value);
  before = news;
  p = mk();
  CHECK(13, news == before + 1 && *p == 5);
  delete p;
  CHECK(14, dlclose(h) == 0);
  std::printf("dlfcn-cxx: ok\n");
  return 0;
}
//--- dlfcn-cxx-lib.cpp
// For dlfcn-cxx.cpp: inline functions, a template and operator new, used by the program and by this dylib. dyld
// binds them all to one definition, the program's.
#include "dlfcn-cxx.h"
int* lib_counter() { return &shared_counter(); }
int* lib_template() { return &Holder<int>::value; }
int* lib_new() { return new int(5); }
