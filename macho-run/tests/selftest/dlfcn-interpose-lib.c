/* libdlinterpose.dylib for dlfcn-interpose.c: replaces strlen in the other images (__DATA,__interpose). Its own
   call of strlen keeps the C library's. */
#include <string.h>
static size_t long_strlen(const char* s) { return strlen(s) + 1000; }
__attribute__((used)) static struct {
  const void* replacement;
  const void* replacee;
} interpose_strlen __attribute__((section("__DATA,__interpose"))) = {(const void*)long_strlen, (const void*)strlen};
int interposer_strlen(const char* s) { return (int)strlen(s); }
