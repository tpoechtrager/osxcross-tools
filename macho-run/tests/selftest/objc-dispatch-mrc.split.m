//--- objc-dispatch-mrc.m
// Dispatch objects without ARC: messages and dispatch_retain/dispatch_release change one reference count, blocks retain
// the objects that they capture, __block variables do not, and a work item runs in an autorelease pool.
#include <Block.h>
#include <dispatch/dispatch.h>
#include <objc/NSObject.h>
#include <stdatomic.h>
#include <stdio.h>

static atomic_int deallocs;

@interface Probe : NSObject
@end
@implementation Probe
- (void)dealloc {
  deallocs++;
  [super dealloc];
}
@end

int main(void) {
  id queue = (id)dispatch_queue_create("mrc", NULL);
  printf("new %lu\n", (unsigned long)[queue retainCount]);
  dispatch_retain((dispatch_queue_t)queue);
  [queue retain];
  printf("retained %lu\n", (unsigned long)[queue retainCount]);
  [queue release];
  dispatch_release((dispatch_queue_t)queue);
  printf("released %lu\n", (unsigned long)[queue retainCount]);
  void (^block)(void) = Block_copy(^{ (void)[queue self]; });
  printf("captured %lu\n", (unsigned long)[queue retainCount]);
  Block_release(block);
  printf("block released %lu\n", (unsigned long)[queue retainCount]);

  Probe* probe = [Probe new];
  block = Block_copy(^{ (void)[probe self]; });
  [probe release];
  printf("probe in a block: %d\n", deallocs);
  Block_release(block);
  printf("block gone: %d\n", deallocs);

  __block Probe* plain = [Probe new];
  block = Block_copy(^{ (void)[plain self]; });
  printf("__block %lu\n", (unsigned long)[plain retainCount]);
  [plain release];
  Block_release(block);
  printf("__block gone: %d\n", deallocs);

  dispatch_queue_t work = dispatch_queue_create(
    "pool", dispatch_queue_attr_make_with_autorelease_frequency(NULL, DISPATCH_AUTORELEASE_FREQUENCY_WORK_ITEM));
  dispatch_async(work, ^{ [[Probe new] autorelease]; });
  dispatch_sync(work, ^{ printf("pool of a work item: %d\n", deallocs); });
  dispatch_release(work);
  printf("global %d\n", [(id)dispatch_get_global_queue(0, 0) retainCount] == (NSUInteger)-1);
  [queue release];
  return 0;
}
//--- objc-dispatch-mrc.expected
new 1
retained 3
released 1
captured 2
block released 1
probe in a block: 0
block gone: 1
__block 1
__block gone: 2
pool of a work item: 3
global 1
