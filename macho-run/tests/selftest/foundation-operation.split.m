//--- foundation-operation.m
/* The completion block of an NSOperation: it runs once, the operation no longer has it then, and what it captures is
   released, also when that is the operation itself and when the operation never starts. The output is compared with
   what macOS 27 prints (foundation-operation.expected). */
#import <Foundation/Foundation.h>
#include <stdatomic.h>

static atomic_int alive, ran;

@interface Captured : NSObject
@end
@implementation Captured
- (instancetype)init {
  atomic_fetch_add(&alive, 1);
  return [super init];
}
- (void)dealloc {
  atomic_fetch_sub(&alive, 1);
}
- (void)use {
  atomic_fetch_add(&ran, 1);
}
@end

static void settle(int runs) {
  for (int i = 0; i < 10000 && (alive || ran < runs); i++)
    usleep(1000);
}

int main(void) {
  @autoreleasepool {
    NSOperationQueue* queue = [NSOperationQueue new];
    for (int i = 0; i < 20; i++) {
      Captured* c = [Captured new];
      NSBlockOperation* op = [NSBlockOperation blockOperationWithBlock:^{ [c use]; }];
      op.completionBlock = ^{ [c use]; };
      [queue addOperation:op];
    }
    [queue waitUntilAllOperationsAreFinished];
  }
  settle(40);
  printf("queue: ran %d, alive %d\n", ran, alive);

  ran = 0;
  @autoreleasepool {
    Captured* c = [Captured new];
    NSBlockOperation* op = [NSBlockOperation blockOperationWithBlock:^{ [c use]; }];
    op.completionBlock = ^{
      printf("in the block: %s\n", op.completionBlock ? "set" : "nil");
      [c use];
    };
    [op start];
    while (ran < 2)
      usleep(1000);
  }
  settle(2);
  printf("captures itself: ran %d, alive %d\n", ran, alive);

  @autoreleasepool {
    Captured* c = [Captured new];
    NSBlockOperation* op = [NSBlockOperation new];
    op.completionBlock = ^{ [c use]; };
  }
  settle(0);
  printf("never started: alive %d\n", alive);
  return 0;
}
//--- foundation-operation.expected
queue: ran 40, alive 0
in the block: nil
captures itself: ran 2, alive 0
never started: alive 0
