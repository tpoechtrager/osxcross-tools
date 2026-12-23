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
