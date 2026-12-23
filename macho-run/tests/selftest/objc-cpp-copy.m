// The function that copies a C++ object of an atomic property may use the atomic properties of objects and structs
// itself: they have locks of their own.
#import <objc/NSObject.h>
#include <stdio.h>
#include <unistd.h>

void objc_copyCppObjectAtomic(void* dest, const void* src, void (*copy)(void*, const void*));
void objc_copyStruct(void* dest, const void* src, ptrdiff_t size, BOOL atomic, BOOL strong);
id objc_getProperty(id self, SEL cmd, ptrdiff_t offset, BOOL atomic);
void objc_setProperty(id self, SEL cmd, ptrdiff_t offset, id value, BOOL atomic, signed char copy);

enum { SLOTS = 1024 }; // enough addresses for every lock

@interface A : NSObject {
@public
  id slots[SLOTS];
}
@end
@implementation A
@end

static A* a;

static void copy(void* dest, const void* src) {
  long value = 1, out[SLOTS];

  for (int i = 0; i < SLOTS; i++) {
    ptrdiff_t offset = (char*)&a->slots[i] - (char*)a;
    objc_setProperty(a, 0, offset, a, YES, 0);
    if (objc_getProperty(a, 0, offset, YES) != a)
      puts("wrong object");
    objc_setProperty(a, 0, offset, nil, YES, 0);
    objc_copyStruct(&out[i], &value, sizeof value, YES, NO);
  }
  *(int*)dest = *(const int*)src;
}

int main(void) {
  int from = 23, to = 0;

  alarm(20);
  @autoreleasepool {
    a = [A new];
    objc_copyCppObjectAtomic(&to, &from, copy);
  }
  printf("copied: %d\n", to);
  return 0;
}
