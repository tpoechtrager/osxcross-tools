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
