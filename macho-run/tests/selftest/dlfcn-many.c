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
