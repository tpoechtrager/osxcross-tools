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
