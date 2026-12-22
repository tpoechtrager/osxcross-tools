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
