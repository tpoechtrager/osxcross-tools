/* The programs of the debugger test (gdbstub_check). */
//--- gdbstub.c
// The program of the debugger test (gdbstub_check in selftest.sh): the line numbers and names are in its patterns.
#include <pthread.h>
#include <stdio.h>

static volatile int counter;

static int square(int x) {
  int y = x * x;
  return y;
}

static void* worker(void* arg) {
  counter += square((int)(long)arg);
  return 0;
}

int main(int argc, char** argv) {
  pthread_t t;
  int total = 0;

  for (int i = 1; i <= 3; i++) {
    total += square(i);
  }

  pthread_create(&t, 0, worker, (void*)4L);
  pthread_join(t, 0);
  printf("total=%d counter=%d\n", total, counter);

  if (argc > 2) {
    volatile int* p = 0;
    *p = 1;
  }

  return total == 14 && counter == 16 ? 0 : 1;
}
//--- gdbstub-dl.c
// The debugger test (gdbstub_check in selftest.sh): a breakpoint in a dylib that dlopen loads (gdbstub-plugin.c).
#include <dlfcn.h>
#include <stdio.h>

int main(int argc, char** argv) {
  void* h = argc > 1 ? dlopen(argv[1], RTLD_NOW) : 0;
  int (*f)(int) = h ? (int (*)(int))dlsym(h, "plugin_triple") : 0;

  printf("plugin_triple=%d\n", f ? f(5) : -1);
  return f ? 0 : 1;
}
//--- gdbstub-plugin.c
// The dylib of the debugger test (gdbstub_check in selftest.sh), loaded with dlopen by gdbstub-dl.c.
int plugin_triple(int x) {
  int r = x * 3;
  return r;
}
