#include <objc/NSObject.h>
@interface Base : NSObject {
@public
  int a;
#ifdef BIG
  long extra[6];
  int b;
#endif
}
- (void)fill;
- (long)sum;
@end
