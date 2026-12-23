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
