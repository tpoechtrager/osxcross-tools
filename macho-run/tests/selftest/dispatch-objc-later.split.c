//--- dispatch-objc-later.c
// A C program that uses libdispatch and loads libobjc later: the objects made before are Objective-C objects then.
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <stdio.h>

static int finalized;
static void finalizer(void* context) {
  finalized++;
  dispatch_semaphore_signal(context);
}
static void count(void* context) {
  ++*(int*)context;
}

int main(void) {
  int n = 0;
#ifdef WITHOUT_LIBOBJC // on macOS libSystem itself loads libobjc
  if (dlopen("/usr/lib/libobjc.A.dylib", RTLD_LAZY | RTLD_NOLOAD)) {
    printf("libobjc is loaded\n");
    return 1;
  }
#endif
  dispatch_semaphore_t done = dispatch_semaphore_create(0);
  dispatch_queue_t queue = dispatch_queue_create("early", NULL);
  dispatch_set_context(queue, done);
  dispatch_set_finalizer_f(queue, finalizer);
  dispatch_group_t group = dispatch_group_create();
  dispatch_group_async_f(group, queue, &n, count);
  dispatch_group_wait(group, DISPATCH_TIME_FOREVER);

  void* objc = dlopen("/usr/lib/libobjc.A.dylib", RTLD_LAZY);
  void* (*retain)(void*) = (void* (*)(void*))dlsym(objc, "objc_retain");
  void (*release)(void*) = (void (*)(void*))dlsym(objc, "objc_release");
  const char* (*name)(void*) = (const char* (*)(void*))dlsym(objc, "object_getClassName");
  if (!retain || !release || !name)
    return 2;
  printf("%s %s %s\n", name(queue), name(group), name(dispatch_get_main_queue()));
  retain(queue);
  dispatch_release(queue);
  dispatch_group_async_f(group, queue, &n, count);
  dispatch_group_wait(group, DISPATCH_TIME_FOREVER);
  printf("calls %d, finalized %d\n", n, finalized);
  release(queue);
  dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
  printf("finalized %d\n", finalized);
  release(group);
  dispatch_release(done);
  return 0;
}
//--- dispatch-objc-later.expected
OS_dispatch_queue_serial OS_dispatch_group OS_dispatch_queue_main
calls 2, finalized 0
finalized 1
