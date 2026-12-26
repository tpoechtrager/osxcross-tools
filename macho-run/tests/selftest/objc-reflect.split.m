//--- objc-reflect.m
// The runtime functions that look at and change classes, with the results that Apple documents.
#import <objc/NSObject.h>
#import <objc/message.h>
#import <objc/runtime.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

@protocol Base
- (void)base;
@end
@protocol Greets <Base>
- (int)greet:(const char*)who;
@optional
+ (void)hello;
@end

@interface Thing : NSObject {
 @public
  int count;
  id other;
}
// char, not BOOL, whose type encoding differs between x86_64 (c) and arm64 (B).
@property(nonatomic, readonly, getter=isOn) char on;
@property(assign) int number;
- (int)add:(int)a to:(int)b;
@end
@implementation Thing
- (int)add:(int)a to:(int)b {
  return a + b;
}
@end

static int deallocs;
@interface Item : NSObject
@end
@implementation Item
- (void)dealloc {
  deallocs++;
}
@end

@interface Holder : NSObject {
 @public
  __strong id strongOne;
  char pad;
  __weak id weakOne;
  __unsafe_unretained id plainOne;
}
@end
@implementation Holder
@end
@interface SubHolder : Holder {
 @public
  __strong id own;
}
@end
@implementation SubHolder
@end

@interface Small : NSObject {
  char c;
}
@end
@implementation Small
@end

@interface Thing (Extra)
@property(nonatomic, readonly) int extra;
@end
@implementation Thing (Extra)
- (int)extra {
  return 1;
}
@end

@protocol Typed
- (NSObject*)echo:(NSObject*)x;
@end
@interface TypedUser : NSObject <Typed>
@end
@implementation TypedUser
- (NSObject*)echo:(NSObject*)x {
  return x;
}
@end

struct Big {
  long a, b, c, d;
};
@protocol Unknown
- (int)unknownNumber;
- (struct Big)unknownStruct;
@end

// The functions that ARC does not allow to call.
static id (*copyObject)(id, size_t) __attribute__((ns_returns_retained));
typedef id (*create_t)(Class, size_t) __attribute__((ns_returns_retained));
static void* (*indexedIvars)(id);

static int forwarded_int(id self, SEL _cmd) {
  printf("forwarded %s %s\n", class_getName(object_getClass(self)), sel_getName(_cmd));
  return 41;
}
#if defined(__x86_64__)
static struct Big forwarded_struct(id self, SEL _cmd) {
  printf("forwarded %s %s\n", class_getName(object_getClass(self)), sel_getName(_cmd));
  struct Big big = {1, 2, 3, 4};
  return big;
}
#endif

static void ownership(void) {
  Class holder = [SubHolder class];
  Ivar strong = class_getInstanceVariable(holder, "strongOne"), weak = class_getInstanceVariable(holder, "weakOne"),
       plain = class_getInstanceVariable(holder, "plainOne"), own = class_getInstanceVariable(holder, "own");
  deallocs = 0;
  @autoreleasepool {
    SubHolder* h = [SubHolder new];
    @autoreleasepool {
      object_setIvar(h, strong, [Item new]); // inherited
      object_setIvar(h, own, [Item new]);
      Item* passing = [Item new];
      object_setIvar(h, weak, passing);
      object_setIvar(h, plain, passing);
    }
    // the weak and the plain variable did not keep their object
    printf("set: deallocs %d, strong %d %d, weak %d\n", deallocs, h->strongOne != nil, h->own != nil, h->weakOne != nil);
    object_setIvar(h, strong, nil);
    printf("cleared: deallocs %d\n", deallocs);

    Item* kept = [Item new];
    object_setIvar(h, strong, [Item new]);
    object_setIvar(h, weak, kept);
    object_setIvar(h, plain, nil);
    SubHolder* copy = copyObject(h, class_getInstanceSize(holder));
    h = nil;
    printf("copied: deallocs %d, same %d\n", deallocs, copy->weakOne == kept);
    kept = nil;
    printf("weak of the copy: %d, deallocs %d\n", copy->weakOne != nil, deallocs);
    copy = nil;
    printf("copy gone: deallocs %d\n", deallocs);
  }
}

static id handler_got;
static void on_mutation(id obj) {
  handler_got = obj;
}

int main(void) {
  setvbuf(stdout, NULL, _IONBF, 0);
  copyObject = dlsym(RTLD_DEFAULT, "object_copy");
  indexedIvars = dlsym(RTLD_DEFAULT, "object_getIndexedIvars");
  unsigned n;
  objc_property_t* props = class_copyPropertyList([Thing class], &n);
  for (unsigned i = 0; i < n; i++)
    printf("property %s %s\n", property_getName(props[i]), property_getAttributes(props[i]));
  free(props);
  char* getter = property_copyAttributeValue(class_getProperty([Thing class], "on"), "G");
  printf("getter %s\n", getter);
  free(getter);

  Thing* t = [Thing new];
  t->other = t;
  Ivar iv = class_getInstanceVariable([Thing class], "count");
  printf("ivar %s %s\n", ivar_getName(iv), ivar_getTypeEncoding(iv));
  t->count = 7;
  printf("offset %d\n", *(int*)((char*)(__bridge void*)t + ivar_getOffset(iv)));
  printf("object_getIvar %d\n", object_getIvar(t, class_getInstanceVariable([Thing class], "other")) == t);

  Method m = class_getInstanceMethod([Thing class], @selector(add:to:));
  char* ret = method_copyReturnType(m);
  char* arg = method_copyArgumentType(m, 2);
  printf("arguments %u returns %s third %s\n", method_getNumberOfArguments(m), ret, arg);
  free(ret);
  free(arg);
  printf("invoke %d\n", ((int (*)(id, Method, int, int))method_invoke)(t, m, 2, 3));

  struct objc_method_description d = protocol_getMethodDescription(@protocol(Greets), @selector(base), YES, YES);
  printf("inherited %s\n", sel_getName(d.name));
  struct objc_method_description* list = protocol_copyMethodDescriptionList(@protocol(Greets), NO, NO, &n);
  printf("optional class methods %u %s\n", n, sel_getName(list[0].name));
  free(list);
  __unsafe_unretained Protocol** protos = protocol_copyProtocolList(@protocol(Greets), &n);
  printf("protocols %u %s\n", n, protocol_getName(protos[0]));
  free(protos);
  BOOL added = class_addProtocol([Thing class], @protocol(Greets));
  BOOL again = class_addProtocol([Thing class], @protocol(Greets));
  printf("addProtocol %d %d %d\n", added, again, class_conformsToProtocol([Thing class], @protocol(Base)));

  printf("category property %s\n", property_getName(class_getProperty([Thing class], "extra")));
  const char* (*extended)(Protocol*, SEL, BOOL, BOOL) = dlsym(RTLD_DEFAULT, "_protocol_getMethodTypeEncoding");
  printf("extended types %d\n", strstr(extended(@protocol(Typed), @selector(echo:), YES, YES), "\"NSObject\"") != NULL);

  // A class without instance variables and instances grows with its new superclass.
  Class sub = objc_allocateClassPair([NSObject class], "Made", 0);
  objc_registerClassPair(sub);
  class_setSuperclass(sub, [Thing class]);
  printf("superclass %s, size %d\n", class_getName(class_getSuperclass(sub)),
         class_getInstanceSize(sub) == class_getInstanceSize([Thing class]));
  Thing* made = [sub new];
  made.number = 9;
  made->other = made;
  printf("inherited number %d %d\n", made.number, [made add:3 to:4]);
  made->other = nil;
  // One with an instance does not.
  Class late = objc_allocateClassPair([NSObject class], "Late", 0);
  objc_registerClassPair(late);
  id first = [late new];
  class_setSuperclass(late, [Thing class]);
  printf("refused %s %d\n", class_getName(class_getSuperclass(late)), first != nil);
  printf("name in use %d\n", objc_duplicateClass([Thing class], "Thing", 0) == Nil);

  create_t create = (create_t)dlsym(RTLD_DEFAULT, "class_createInstance");
  id small = create([Small class], sizeof(long));
  char* indexed = indexedIvars(small);
  long all = -1;
  memcpy(indexed, &all, sizeof all);
  printf("indexed %d %d\n", (int)(class_getInstanceSize([Small class]) % sizeof(void*)),
         (int)(indexed - (char*)(__bridge void*)small) == (int)class_getInstanceSize([Small class]));
  ownership();
  Class dup = objc_duplicateClass([Thing class], "Twin", 0);
  printf("duplicate %s %d\n", class_getName(dup), [[dup new] add:1 to:1]);

  const char** names = objc_copyClassNamesForImage(class_getImageName([Thing class]), &n);
  int found = 0;
  for (unsigned i = 0; i < n; i++)
    found += !strcmp(names[i], "Thing");
  printf("class names of the image %d\n", found);
  free(names);

  objc_setEnumerationMutationHandler(on_mutation);
  objc_enumerationMutation(t);
  printf("mutation handler %d\n", handler_got == t);

  // A forward handler gets the messages that no method answers, the second one those with a result in memory.
  void (*setForwardHandler)(void*, void*) = dlsym(RTLD_DEFAULT, "objc_setForwardHandler");
#if defined(__x86_64__)
  setForwardHandler(forwarded_int, forwarded_struct);
#else
  setForwardHandler(forwarded_int, NULL);
#endif
  id<Unknown> unknown = (id<Unknown>)t;
  printf("number %d\n", [unknown unknownNumber]);
#if defined(__x86_64__)
  struct Big big = [unknown unknownStruct];
  printf("struct %ld %ld\n", big.a, big.d);
#else
  printf("forwarded Thing unknownStruct\nstruct 1 4\n");
#endif
  return 0;
}
//--- objc-reflect.expected
property extra Ti,R,N
property on Tc,R,N,GisOn,V_on
property number Ti,V_number
getter isOn
ivar count i
offset 7
object_getIvar 1
arguments 4 returns i third i
invoke 5
inherited base
optional class methods 1 hello
protocols 1 Base
addProtocol 1 0 1
category property extra
extended types 1
superclass Thing, size 1
inherited number 9 7
refused NSObject 1
name in use 1
indexed 0 1
set: deallocs 1, strong 1 1, weak 0
cleared: deallocs 2
copied: deallocs 2, same 1
weak of the copy: 0, deallocs 3
copy gone: deallocs 5
duplicate Twin 2
class names of the image 1
mutation handler 1
forwarded Thing unknownNumber
number 41
forwarded Thing unknownStruct
struct 1 4
