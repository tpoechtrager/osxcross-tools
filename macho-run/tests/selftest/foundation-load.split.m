//--- foundation-load.m
// +load methods of a program that use Foundation: they run after the initializers of the frameworks and before those
// of the program. Classes come before categories.
#import <Foundation/Foundation.h>

static NSMutableDictionary* registry;

@interface NSString (Twice)
- (NSString*)twice;
@end
@implementation NSString (Twice)
+ (void)load {
  printf("category: %s, %lu registered\n", [@"ab" twice].UTF8String, (unsigned long)registry.count);
}
- (NSString*)twice {
  return [self stringByAppendingString:self];
}
@end

@interface Registered : NSObject
@end
@implementation Registered
+ (void)load {
  registry = [NSMutableDictionary dictionary];
  registry[NSStringFromClass(self)] = @[ @1, @2.5 ];
  printf("class: %s\n", [[registry allKeys] componentsJoinedByString:@","].UTF8String);
}
@end

__attribute__((constructor)) static void constructor(void) {
  printf("constructor: %lu registered\n", (unsigned long)registry.count);
}

int main(void) {
  @autoreleasepool {
    printf("main: %s\n", [registry[@"Registered"] componentsJoinedByString:@" "].UTF8String);
  }
  return 0;
}
//--- foundation-load.expected
class: Registered
category: abab, 1 registered
constructor: 1 registered
main: 1 2.5
