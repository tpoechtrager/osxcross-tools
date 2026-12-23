// Objects with instance variables that have a destructor, made and destroyed while another thread adds methods to
// their class, which makes its method table grow.
#import <objc/NSObject.h>
#import <objc/runtime.h>
#include <pthread.h>
#include <stdio.h>

#define CLASS(n)                    \
  @interface A##n : NSObject {      \
    id member;                      \
  }                                 \
  @end                              \
  @implementation A##n              \
  @end
#define TEN(t) CLASS(t##0) CLASS(t##1) CLASS(t##2) CLASS(t##3) CLASS(t##4) CLASS(t##5) CLASS(t##6) CLASS(t##7) \
  CLASS(t##8) CLASS(t##9)
TEN(1) TEN(2) TEN(3) TEN(4) TEN(5) TEN(6) TEN(7) TEN(8) TEN(9)

#define CLASSES 90
#define METHODS 2000

static Class volatile current;
static volatile int stop;
static volatile long made;

static void method(id self, SEL _cmd) {
}

static void* make(void* p) {
  while (!stop)
    @autoreleasepool {
      (void)[[current alloc] init];
      made++;
    }
  return p;
}

int main(void) {
  static SEL sels[METHODS];
  static Class classes[CLASSES];
  char name[16];
  pthread_t t;

  for (int i = 0; i < CLASSES; i++) {
    snprintf(name, sizeof name, "A%d", 10 + i);
    classes[i] = objc_getClass(name);
  }
  for (int i = 0; i < METHODS; i++) {
    snprintf(name, sizeof name, "m%d", i);
    sels[i] = sel_registerName(name);
  }
  current = classes[0];
  if (pthread_create(&t, 0, make, 0))
    return 1;
  for (int k = 0; k < CLASSES; k++) {
    current = classes[k];
    // The methods come while the other thread makes objects of this class.
    for (long n = made; made < n + 2;)
      ;
    for (int i = 0; i < METHODS; i++)
      class_addMethod(classes[k], sels[i], (IMP)method, "v@:");
  }
  stop = 1;
  pthread_join(t, 0);
  puts("ok");
  return 0;
}
