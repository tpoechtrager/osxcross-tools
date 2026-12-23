// The debugger test (gdbstub_check in selftest.sh): a breakpoint in a dylib that dlopen loads (gdbstub-plugin.c).
#include <dlfcn.h>
#include <stdio.h>

int main(int argc, char** argv) {
  void* h = argc > 1 ? dlopen(argv[1], RTLD_NOW) : 0;
  int (*f)(int) = h ? (int (*)(int))dlsym(h, "plugin_triple") : 0;

  printf("plugin_triple=%d\n", f ? f(5) : -1);
  return f ? 0 : 1;
}
