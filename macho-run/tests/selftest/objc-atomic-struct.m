// An atomic property of a large struct: a reader never sees parts of two values that the writer set.
#import <objc/NSObject.h>
#include <pthread.h>
#include <stdio.h>

typedef struct {
  long v[64];
} S;

@interface A : NSObject
@property(atomic, assign) S s;
@end
@implementation A
@end

static A* a;
static volatile int stop;

static void* write_values(void* p) {
  for (long i = 0; !stop; i++) {
    S s;
    for (int k = 0; k < 64; k++)
      s.v[k] = i;
    a.s = s;
  }
  return p;
}

int main(void) {
  a = [A new];
  pthread_t t;
  if (pthread_create(&t, 0, write_values, 0))
    return 1;
  long torn = 0;
  while (!a.s.v[0])
    ;
  for (long i = 0; i < 300000; i++) {
    S s = a.s;
    for (int k = 1; k < 64; k++)
      if (s.v[k] != s.v[0]) {
        torn++;
        break;
      }
  }
  stop = 1;
  pthread_join(t, 0);
  printf("torn: %ld\n", torn);
  return 0;
}
