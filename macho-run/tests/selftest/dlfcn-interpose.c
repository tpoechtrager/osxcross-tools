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
