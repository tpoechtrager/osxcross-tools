// An override of retain that a thread adds while objc_retain looks the class up takes effect afterwards.
#import <Foundation/NSObject.h>
#include <objc/runtime.h>
#include <pthread.h>
#include <stdio.h>

#define CLASSES 20000

extern id objc_retain(id);

static int hits;
static id mine(id self, SEL cmd) {
  hits++;
  return self;
}

static Class volatile cls;
static int go, done;

static void* add(void* a) {
  for (int i = 1; i <= CLASSES; i++) {
    while (__atomic_load_n(&go, __ATOMIC_ACQUIRE) != i)
      ;
    for (volatile int k = i % 200; k; k--) // a different moment of the lookup each time
      ;
    class_addMethod(cls, sel_registerName("retain"), (IMP)mine, "@@:");
    __atomic_store_n(&done, i, __ATOMIC_RELEASE);
  }
  return a;
}

int main(void) {
  pthread_t t;
  int missed = 0;
  char name[16];

  pthread_create(&t, 0, add, 0);
  for (int i = 1; i <= CLASSES; i++) {
    snprintf(name, sizeof name, "C%d", i);
    Class c = objc_allocateClassPair([NSObject class], name, 0);
    objc_registerClassPair(c);
    id o = class_createInstance(c, 0);
    cls = c;
    __atomic_store_n(&go, i, __ATOMIC_RELEASE);
    objc_retain(o);
    while (__atomic_load_n(&done, __ATOMIC_ACQUIRE) != i)
      ;
    int before = hits;
    objc_retain(o);
    missed += hits == before;
  }
  pthread_join(t, 0);
  printf("overrides missed: %d of %d\n", missed, CLASSES);
  return 0;
}
