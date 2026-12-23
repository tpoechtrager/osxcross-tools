#import "MyThing.h"
#import "MyPrivate.h"

@implementation MyThing
- (NSString *)name { return MyPrivateName(); }
@end

NSString *MyPrivateName(void) { return @"thing"; }
