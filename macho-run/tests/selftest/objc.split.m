/* The Objective-C runtime: allocation, reference counting, ivars, blocks as methods. */
//--- objc-alloc.m
// +alloc of a class that overrides +allocWithZone: (a class cluster) goes through that method, as in objc4.
#import <objc/NSObject.h>
#import <objc/runtime.h>
#include <stdio.h>

@interface Cluster : NSObject
@end
@interface Concrete : Cluster
@end
@implementation Cluster
+ (id)allocWithZone:(struct _NSZone*)zone {
  if (self == [Cluster class]) {
    printf("Cluster allocWithZone:\n");
    return [Concrete allocWithZone:zone];
  }
  return [super allocWithZone:zone];
}
@end
@implementation Concrete
@end

int main(void) {
  @autoreleasepool {
    printf("alloc: %s\n", class_getName([[[Cluster alloc] init] class]));
    printf("new: %s\n", class_getName([[Cluster new] class]));
    printf("plain: %s\n", class_getName([[[NSObject alloc] init] class]));
  }
  return 0;
}
//--- objc-alloc.expected
Cluster allocWithZone:
alloc: Concrete
Cluster allocWithZone:
new: Concrete
plain: NSObject
//--- objc-mrc.m
// Manual reference counting and a subclass whose superclass in a dylib has more instance variables than the
// header that the subclass was compiled with (the runtime moves the subclass's instance variables).
#include "objc-slide-base.h"
#include <objc/runtime.h>
#include <stdio.h>

void* objc_autoreleasePoolPush(void);
void objc_autoreleasePoolPop(void*);

static int deallocs;

@interface Item : NSObject
@end
@implementation Item
- (void)dealloc {
  deallocs++;
  printf("dealloc Item\n");
  [super dealloc];
}
@end

@interface Derived : Base {
@public
  int mine[4];
}
@end
@implementation Derived
@end

int main(void) {
  Item* it = [[Item alloc] init];
  printf("retainCount %lu\n", (unsigned long)[it retainCount]);
  [it retain];
  [it retain];
  printf("retainCount %lu\n", (unsigned long)[it retainCount]);
  [it release];
  [it release];
  printf("retainCount %lu\n", (unsigned long)[it retainCount]);
  void* pool = objc_autoreleasePoolPush();
  [[it retain] autorelease];
  printf("in pool %lu, deallocs %d\n", (unsigned long)[it retainCount], deallocs);
  objc_autoreleasePoolPop(pool);
  printf("after pool %lu, deallocs %d\n", (unsigned long)[it retainCount], deallocs);
  [it release];
  printf("deallocs %d\n", deallocs);

  Derived* d = [Derived new];
  for (int i = 0; i < 4; i++) d->mine[i] = 1000 + i;
  [d fill];
  long s = 0;
  for (int i = 0; i < 4; i++) s += d->mine[i];
  printf("base sum %ld, mine sum %ld\n", [d sum], s);
  printf("size >= base %d\n", class_getInstanceSize([Derived class]) >= class_getInstanceSize([Base class]) + 16);
  [d release];
  return 0;
}
//--- objc-mrc.expected
retainCount 1
retainCount 3
retainCount 1
in pool 2, deallocs 0
after pool 1, deallocs 0
dealloc Item
deallocs 1
base sum 618, mine sum 4006
size >= base 1
//--- objc-slide-base.m
// The superclass of objc-mrc.m, in a dylib. It defines BIG, so it is larger than objc-mrc.m sees it.
#define BIG 1
#include "objc-slide-base.h"
@implementation Base
- (void)fill {
  a = 1;
  for (int i = 0; i < 6; i++) extra[i] = 100 + i;
  b = 2;
}
- (long)sum {
  long s = a + b;
  for (int i = 0; i < 6; i++) s += extra[i];
  return s;
}
@end
//--- objc-ivars.m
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
//--- objc-ivars.expected
ok
//--- objc-atomic-struct.m
// An atomic property of a large struct: a reader never sees parts of two values that the writer set.
#import <objc/NSObject.h>
#include <pthread.h>
#include <stdio.h>

typedef struct {
  long v[64];
} S;

@interface A : NSObject
@property(atomic, assign) S s;
@end
@implementation A
@end

static A* a;
static volatile int stop;

static void* write_values(void* p) {
  for (long i = 0; !stop; i++) {
    S s;
    for (int k = 0; k < 64; k++)
      s.v[k] = i;
    a.s = s;
  }
  return p;
}

int main(void) {
  a = [A new];
  pthread_t t;
  if (pthread_create(&t, 0, write_values, 0))
    return 1;
  long torn = 0;
  while (!a.s.v[0])
    ;
  for (long i = 0; i < 300000; i++) {
    S s = a.s;
    for (int k = 1; k < 64; k++)
      if (s.v[k] != s.v[0]) {
        torn++;
        break;
      }
  }
  stop = 1;
  pthread_join(t, 0);
  printf("torn: %ld\n", torn);
  return 0;
}
//--- objc-atomic-struct.expected
torn: 0
//--- objc-cpp-copy.m
// The function that copies a C++ object of an atomic property may use the atomic properties of objects and structs
// itself: they have locks of their own.
#import <objc/NSObject.h>
#include <stdio.h>
#include <unistd.h>

void objc_copyCppObjectAtomic(void* dest, const void* src, void (*copy)(void*, const void*));
void objc_copyStruct(void* dest, const void* src, ptrdiff_t size, BOOL atomic, BOOL strong);
id objc_getProperty(id self, SEL cmd, ptrdiff_t offset, BOOL atomic);
void objc_setProperty(id self, SEL cmd, ptrdiff_t offset, id value, BOOL atomic, signed char copy);

enum { SLOTS = 1024 }; // enough addresses for every lock

@interface A : NSObject {
@public
  id slots[SLOTS];
}
@end
@implementation A
@end

static A* a;

static void copy(void* dest, const void* src) {
  long value = 1, out[SLOTS];

  for (int i = 0; i < SLOTS; i++) {
    ptrdiff_t offset = (char*)&a->slots[i] - (char*)a;
    objc_setProperty(a, 0, offset, a, YES, 0);
    if (objc_getProperty(a, 0, offset, YES) != a)
      puts("wrong object");
    objc_setProperty(a, 0, offset, nil, YES, 0);
    objc_copyStruct(&out[i], &value, sizeof value, YES, NO);
  }
  *(int*)dest = *(const int*)src;
}

int main(void) {
  int from = 23, to = 0;

  alarm(20);
  @autoreleasepool {
    a = [A new];
    objc_copyCppObjectAtomic(&to, &from, copy);
  }
  printf("copied: %d\n", to);
  return 0;
}
//--- objc-cpp-copy.expected
copied: 23
//--- objc-rr-race.m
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
//--- objc-rr-race.expected
overrides missed: 0 of 20000
//--- objc-impblock.m
// Methods made from blocks (imp_implementationWithBlock), class_replaceMethod, method_exchangeImplementations,
// +resolveClassMethod:, and forwarding to another object without NSInvocation (-forwardingTargetForSelector:).
#include <objc/NSObject.h>
#include <objc/runtime.h>
#include <objc/message.h>
#include <stdio.h>

@interface Thing : NSObject
- (int)one;
- (int)two;
@end
@implementation Thing
- (int)one { return 1; }
- (int)two { return 2; }
+ (BOOL)resolveClassMethod:(SEL)sel {
  if (sel == sel_registerName("classAnswer")) {
    class_addMethod(object_getClass(self), sel, imp_implementationWithBlock(^int(id cls) { return 5; }), "i@:");
    return YES;
  }
  return NO;
}
@end

@interface Target : NSObject
- (int)add:(int)a to:(int)b;
@end
@implementation Target
- (int)add:(int)a to:(int)b { return a + b + 1000; }
@end

@interface Proxyish : NSObject
@end
@implementation Proxyish
- (id)forwardingTargetForSelector:(SEL)sel { return [Target new]; }
@end

int main(void) {
  __block int calls = 0;
  int base = 40;
  IMP imp = imp_implementationWithBlock(^int(id self, int x, double y) {
    calls++;
    return base + x + (int)y + (self != nil);
  });
  class_addMethod([Thing class], sel_registerName("combine:with:"), imp, "i@:id");
  Thing* t = [Thing new];
  int r = ((int (*)(id, SEL, int, double))objc_msgSend)(t, sel_registerName("combine:with:"), 1, 2.5);
  printf("block method %d, calls %d\n", r, calls);
  printf("imp_getBlock same %d\n", imp_getBlock(imp) != nil);
  printf("classAnswer %d\n", ((int (*)(id, SEL))objc_msgSend)((id)[Thing class], sel_registerName("classAnswer")));
  method_exchangeImplementations(class_getInstanceMethod([Thing class], @selector(one)),
                                 class_getInstanceMethod([Thing class], @selector(two)));
  printf("exchanged %d %d\n", [t one], [t two]);
  class_replaceMethod([Thing class], @selector(one), imp_implementationWithBlock(^int(id self) { return 11; }), "i@:");
  printf("replaced %d\n", [t one]);
  printf("removed %d\n", imp_removeBlock(imp));
  printf("forwarded %d\n", [(Target*)[Proxyish new] add:1 to:2]);
  return 0;
}
//--- objc-impblock.expected
block method 44, calls 1
imp_getBlock same 1
classAnswer 5
exchanged 2 1
replaced 11
removed 1
forwarded 1003
