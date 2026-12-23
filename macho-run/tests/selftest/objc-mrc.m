// Manual reference counting and a subclass whose superclass in a dylib has more instance variables than the
// header that the subclass was compiled with (the runtime moves the subclass's instance variables).
#include "objc-slide-base.h"
#include <objc/runtime.h>
#include <stdio.h>

void* objc_autoreleasePoolPush(void);
void objc_autoreleasePoolPop(void*);

static int deallocs;

@interface Item : NSObject
@end
@implementation Item
- (void)dealloc {
  deallocs++;
  printf("dealloc Item\n");
  [super dealloc];
}
@end

@interface Derived : Base {
@public
  int mine[4];
}
@end
@implementation Derived
@end

int main(void) {
  Item* it = [[Item alloc] init];
  printf("retainCount %lu\n", (unsigned long)[it retainCount]);
  [it retain];
  [it retain];
  printf("retainCount %lu\n", (unsigned long)[it retainCount]);
  [it release];
  [it release];
  printf("retainCount %lu\n", (unsigned long)[it retainCount]);
  void* pool = objc_autoreleasePoolPush();
  [[it retain] autorelease];
  printf("in pool %lu, deallocs %d\n", (unsigned long)[it retainCount], deallocs);
  objc_autoreleasePoolPop(pool);
  printf("after pool %lu, deallocs %d\n", (unsigned long)[it retainCount], deallocs);
  [it release];
  printf("deallocs %d\n", deallocs);

  Derived* d = [Derived new];
  for (int i = 0; i < 4; i++) d->mine[i] = 1000 + i;
  [d fill];
  long s = 0;
  for (int i = 0; i < 4; i++) s += d->mine[i];
  printf("base sum %ld, mine sum %ld\n", [d sum], s);
  printf("size >= base %d\n", class_getInstanceSize([Derived class]) >= class_getInstanceSize([Base class]) + 16);
  [d release];
  return 0;
}
