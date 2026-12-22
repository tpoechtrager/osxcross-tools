// Objective-C without Foundation: classes, categories, protocols, +load and +initialize, ARC, weak references,
// autorelease pools, blocks, exceptions, @synchronized, associated objects, the runtime functions.
#include <objc/NSObject.h>
#include <objc/runtime.h>
#include <objc/message.h>
#include <stdio.h>
#include <string.h>

static int deallocs;

@protocol Named
- (const char*)name;
@optional
- (int)optional;
@end

@protocol Greeter <Named>
- (void)greet;
@end

@interface Animal : NSObject <Greeter> {
@public
  int legs;
}
@property(nonatomic, strong) id friend;
@property(atomic, assign) int age;
@property(nonatomic, weak) id weakFriend;
+ (instancetype)animalWithLegs:(int)n;
- (const char*)sound;
@end

@implementation Animal
+ (void)load {
  printf("+load Animal\n");
}
+ (void)initialize {
  printf("+initialize %s\n", class_getName(self));
}
+ (instancetype)animalWithLegs:(int)n {
  Animal* a = [[self alloc] init];
  a->legs = n;
  return a;
}
- (const char*)sound {
  return "...";
}
- (const char*)name {
  return "animal";
}
- (void)greet {
  printf("%s says %s with %d legs\n", [self name], [self sound], legs);
}
- (void)dealloc {
  deallocs++;
  printf("dealloc %s\n", [self name]);
}
@end

@interface Dog : Animal
@property(nonatomic, copy) void (^trick)(void);
@end

@implementation Dog
- (const char*)sound {
  return "woof";
}
- (const char*)name {
  return "dog";
}
- (void)greet {
  printf("dog: ");
  [super greet];
}
@end

@interface Animal (Extra)
- (int)doubleLegs;
@end

@implementation Animal (Extra)
+ (void)load {
  printf("+load Animal(Extra)\n");
}
- (int)doubleLegs {
  return legs * 2;
}
@end

@interface Problem : NSObject
@property(nonatomic) int code;
@end
@implementation Problem
@end

@interface OtherProblem : Problem
@end
@implementation OtherProblem
@end

@interface Dynamic : NSObject
@end

@interface NSObject (Answer)
- (int)answer;
@end

static int dynamicMethod(id self, SEL _cmd) {
  return 42;
}

@implementation Dynamic
+ (BOOL)resolveInstanceMethod:(SEL)sel {
  if (sel == @selector(answer)) {
    class_addMethod(self, sel, (IMP)dynamicMethod, "i@:");
    return YES;
  }
  return [super resolveInstanceMethod:sel];
}
- (id)forwardingTargetForSelector:(SEL)sel {
  if (sel == @selector(doubleLegs))
    return [Animal animalWithLegs:21];
  return nil;
}
@end

static void exceptions(void) {
  @try {
    Problem* p = [Problem new];
    p.code = 7;
    @throw p;
  } @catch (OtherProblem* e) {
    printf("wrong handler\n");
  } @catch (Problem* e) {
    printf("caught Problem %d\n", e.code);
  } @finally {
    printf("finally 1\n");
  }
  @try {
    @try {
      @throw [OtherProblem new];
    } @finally {
      printf("finally inner\n");
    }
  } @catch (id e) {
    printf("caught id %s\n", class_getName([e class]));
  }
  @try {
    @try {
      @throw [Problem new];
    } @catch (Problem* e) {
      printf("rethrow\n");
      @throw;
    }
  } @catch (Problem* e) {
    printf("caught rethrown %s\n", class_getName(object_getClass(e)));
  }
}

int main(void) {
  printf("main\n");
  @autoreleasepool {
    Dog* d = [Dog animalWithLegs:4];
    [d greet];
    printf("doubleLegs %d\n", [d doubleLegs]);
    printf("isKindOfClass Animal %d, isMemberOfClass Animal %d\n", [d isKindOfClass:[Animal class]],
           [d isMemberOfClass:[Animal class]]);
    printf("conforms Named %d, Greeter %d\n", [d conformsToProtocol:@protocol(Named)],
           [Dog conformsToProtocol:@protocol(Greeter)]);
    printf("responds greet %d, optional %d\n", [d respondsToSelector:@selector(greet)],
           [d respondsToSelector:@selector(optional)]);
    printf("class %s super %s meta %d\n", class_getName([d class]), class_getName([d superclass]),
           class_isMetaClass(object_getClass([Dog class])));
    printf("protocol %s\n", protocol_getName(@protocol(Greeter)));

    // Properties, weak references, ARC
    Animal* cat = [Animal animalWithLegs:3];
    d.friend = cat;
    d.age = 5;
    printf("age %d friend legs %d\n", d.age, ((Animal*)d.friend)->legs);
    __weak Animal* weakCat = cat;
    d.weakFriend = cat;
    cat = nil;
    printf("weak still there %d\n", weakCat != nil);
    d.friend = nil;
    printf("weak after release %d %d\n", weakCat != nil, d.weakFriend != nil);

    // Blocks
    __block int counter = 0;
    Animal* captured = [Animal animalWithLegs:8];
    void (^inc)(int) = ^(int n) {
      counter += n;
      printf("block sees %d legs\n", captured->legs);
    };
    captured = nil;
    inc(2);
    inc(3);
    printf("counter %d\n", counter);
    d.trick = ^{
      printf("trick %d\n", counter);
    };
    d.trick();
    id blockObj = [inc copy];
    printf("block class %s\n", class_getName(object_getClass(blockObj)));
    inc = nil;
    blockObj = nil;
    printf("deallocs %d\n", deallocs);

    // Runtime
    Dynamic* dyn = [Dynamic new];
    printf("dynamic %d\n", [(id)dyn answer]);
    printf("forwarded %d\n", [(id)dyn doubleLegs]);
    Method m = class_getInstanceMethod([Dog class], @selector(sound));
    printf("method %s types %s\n", sel_getName(method_getName(m)), method_getTypeEncoding(m) ? "yes" : "no");
    static char key;
    objc_setAssociatedObject(d, &key, [Animal animalWithLegs:1], OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    printf("associated legs %d\n", ((Animal*)objc_getAssociatedObject(d, &key))->legs);
    @synchronized(d) {
      @synchronized(d) {
        printf("synchronized twice\n");
      }
    }
    exceptions();
  }
  printf("deallocs after pool %d\n", deallocs);
  return 0;
}
