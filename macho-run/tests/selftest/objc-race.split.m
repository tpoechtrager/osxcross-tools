//--- objc-race.m
// Threads that race for an object's last reference: the getter of an atomic associated object and a weak load
// must not return a freed one, also for a class that counts its references itself. And first allocations of
// class clusters from several threads at the same time. A +load waits for a thread that uses the runtime.
#import <objc/NSObject.h>
#import <objc/runtime.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>

#define ROUNDS 500
#define MAGIC 0x5a5a5a5a

@interface Value : NSObject {
 @public
  int magic;
}
@end
@implementation Value
- (instancetype)init {
  magic = MAGIC;
  return self;
}
- (void)dealloc {
  magic = 0;
}
@end

// Counts its references itself, as the classes of CoreFoundation do. MRC is not needed: NSObject's methods are
// overridden by name through class_addMethod.
static int counted_live;

@interface Counted : Value {
 @public
  int count;
}
@end
@implementation Counted
- (instancetype)init {
  self = [super init];
  count = 1;
  __atomic_add_fetch(&counted_live, 1, __ATOMIC_SEQ_CST);
  return self;
}
- (BOOL)retainWeakReference {
  int n = __atomic_load_n(&count, __ATOMIC_SEQ_CST);
  while (n)
    if (__atomic_compare_exchange_n(&count, &n, n + 1, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
      return YES;
  return NO;
}
@end

// Plain C pointers: ARC would retain in retain.
static void* counted_retain(void* self, SEL _cmd) {
  __atomic_add_fetch(&((__bridge __unsafe_unretained Counted*)self)->count, 1, __ATOMIC_SEQ_CST);
  return self;
}

static void counted_release(void* self, SEL _cmd) {
  __unsafe_unretained Counted* counted = (__bridge __unsafe_unretained Counted*)self;
  if (__atomic_sub_fetch(&counted->count, 1, __ATOMIC_SEQ_CST) == 0) {
    __atomic_sub_fetch(&counted_live, 1, __ATOMIC_SEQ_CST);
    SEL dealloc = sel_registerName("dealloc");
    ((void (*)(void*, SEL))class_getMethodImplementation([Counted class], dealloc))(self, dealloc);
  }
}

static Value* holder;
static __weak Value* shared;
static const char key;
static int bad, stop;

static void* get_associated(void* arg) {
  while (!__atomic_load_n(&stop, __ATOMIC_SEQ_CST)) {
    @autoreleasepool {
      Value* v = objc_getAssociatedObject(holder, &key);
      if (v && v->magic != MAGIC)
        __atomic_add_fetch(&bad, 1, __ATOMIC_SEQ_CST);
    }
    sched_yield(); // the green threads of the emulator take turns
  }
  return 0;
}

static void* load_weak(void* arg) {
  while (!__atomic_load_n(&stop, __ATOMIC_SEQ_CST)) {
    @autoreleasepool {
      Value* v = shared;
      if (v && v->magic != MAGIC)
        __atomic_add_fetch(&bad, 1, __ATOMIC_SEQ_CST);
    }
    sched_yield();
  }
  return 0;
}

static void churn(Class cls, void* (*reader)(void*), int associated) {
  pthread_t threads[2];
  __atomic_store_n(&stop, 0, __ATOMIC_SEQ_CST);
  for (int i = 0; i < 2; i++)
    pthread_create(&threads[i], 0, reader, 0);
  for (int i = 0; i < ROUNDS; i++) {
    @autoreleasepool {
      Value* v = [[cls alloc] init];
      if (associated) {
        objc_setAssociatedObject(holder, &key, v, OBJC_ASSOCIATION_RETAIN);
      } else {
        shared = v;
      }
    }
  }
  if (associated)
    objc_setAssociatedObject(holder, &key, nil, OBJC_ASSOCIATION_RETAIN);
  __atomic_store_n(&stop, 1, __ATOMIC_SEQ_CST);
  for (int i = 0; i < 2; i++)
    pthread_join(threads[i], 0);
}

@interface Cluster : Value
@end
@interface Concrete : Cluster
@end
@implementation Cluster
+ (id)allocWithZone:(struct _NSZone*)zone {
  if (self == [Cluster class])
    return [Concrete allocWithZone:zone];
  return [super allocWithZone:zone];
}
@end
@implementation Concrete
@end

static void* first_alloc(void* arg) {
  for (int i = 0; i < 100; i++) {
    @autoreleasepool {
      id o = [[Cluster alloc] init];
      if (object_getClass(o) != [Concrete class])
        __atomic_add_fetch(&bad, 1, __ATOMIC_SEQ_CST);
    }
  }
  return 0;
}

static int loaded_bad = -1;

static void* used_by_load(void* arg) {
  @autoreleasepool {
    Value* object = [Value new];
    Value* value = [Value new];
    objc_setAssociatedObject(object, &key, value, OBJC_ASSOCIATION_RETAIN);
    __weak Value* weak = value;
    loaded_bad = objc_getAssociatedObject(object, &key) != value || weak != value;
  }
  return 0;
}

@interface Loaded : NSObject
@end
@implementation Loaded
+ (void)load {
  pthread_t thread;
  pthread_create(&thread, 0, used_by_load, 0);
  pthread_join(thread, 0);
}
@end

int main(void) {
  setvbuf(stdout, NULL, _IONBF, 0);
  printf("load: %d bad\n", loaded_bad);
  pthread_t threads[4];
  for (int i = 0; i < 4; i++)
    pthread_create(&threads[i], 0, first_alloc, 0);
  for (int i = 0; i < 4; i++)
    pthread_join(threads[i], 0);
  printf("cluster: %d bad\n", bad);

  class_addMethod([Counted class], sel_registerName("retain"), (IMP)counted_retain, "@@:");
  class_addMethod([Counted class], sel_registerName("release"), (IMP)counted_release, "v@:");
  holder = [Value new];
  churn([Value class], get_associated, 1);
  printf("associated: %d bad\n", bad);
  churn([Value class], load_weak, 0);
  printf("weak: %d bad\n", bad);
  churn([Counted class], load_weak, 0);
  printf("weak, own count: %d bad, %d left\n", bad, counted_live);
  churn([Counted class], get_associated, 1);
  printf("associated, own count: %d bad, %d left\n", bad, counted_live);
  return 0;
}
//--- objc-race.expected
load: 0 bad
cluster: 0 bad
associated: 0 bad
weak: 0 bad
weak, own count: 0 bad, 0 left
associated, own count: 0 bad, 0 left
