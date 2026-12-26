#import "Greeter.h"

@implementation Greeter
- (NSString *)greet:(NSString *)name {
  return [@"Hello " stringByAppendingString:name];
}
@end
