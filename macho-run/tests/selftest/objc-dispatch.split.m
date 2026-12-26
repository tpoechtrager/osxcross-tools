//--- objc-dispatch.m
// Dispatch objects as Objective-C objects with libobjc alone, compiled with ARC: retains and releases of the compiler,
// weak references, associated objects, blocks, @synchronized, classes, finalizers and os_log handles.
#include <dispatch/dispatch.h>
#include <objc/NSObject.h>
#include <objc/runtime.h>
#include <os/log.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static atomic_int finalized, deallocs;
static char key;

static void finalizer(void* context) {
  finalized++;
  dispatch_semaphore_signal((__bridge dispatch_semaphore_t)context);
}

@interface Probe : NSObject
@end
@implementation Probe
- (void)dealloc {
  deallocs++;
}
@end

@interface Owner : NSObject
@property(strong) dispatch_queue_t queue;
@property(nonatomic, strong) dispatch_group_t group;
@property(nonatomic, strong) dispatch_semaphore_t semaphore;
@property(nonatomic, strong) dispatch_source_t source;
@property(weak) dispatch_queue_t weakQueue;
@end
@implementation Owner
@end

static void show(const char* name, id obj) {
  printf("%s:", name);
  for (Class c = object_getClass(obj); c && c != [NSObject class]; c = class_getSuperclass(c))
    if (!strstr(class_getName(c), "executor") && !strstr(class_getName(c), "NS")) // differs between versions of macOS
      printf(" %s", class_getName(c));
  printf("\n");
}

static void classes(void) {
  dispatch_data_t data = dispatch_data_create("abc", 3, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
  show("serial", dispatch_queue_create("s", NULL));
  show("concurrent", dispatch_queue_create("c", DISPATCH_QUEUE_CONCURRENT));
  show("global", dispatch_get_global_queue(0, 0));
  show("main", dispatch_get_main_queue());
  show("attr", DISPATCH_QUEUE_CONCURRENT);
  show("group", dispatch_group_create());
  show("semaphore", dispatch_semaphore_create(0));
  dispatch_source_t source = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
  show("source", source);
  dispatch_resume(source); // the last release of an inactive source is an error
  show("data", data);
  show("empty", dispatch_data_empty);
  show("log", OS_LOG_DEFAULT);
  id queue = dispatch_queue_create("s", NULL);
  printf("kind %d %d, member %d, protocol %d %d, class %d\n", [queue isKindOfClass:objc_getClass("OS_dispatch_queue")],
         [queue isKindOfClass:objc_getClass("OS_dispatch_group")],
         [queue isMemberOfClass:objc_getClass("OS_dispatch_queue_serial")],
         [queue conformsToProtocol:@protocol(OS_dispatch_queue)], [queue conformsToProtocol:@protocol(OS_dispatch_group)],
         [queue class] == objc_getClass("OS_dispatch_queue_serial"));
  printf("equal %d %d, hash %d\n", [queue isEqual:queue], [queue isEqual:dispatch_get_main_queue()],
         [queue hash] == (NSUInteger)(__bridge void*)queue);
}

static void calls(void) {
  __block int n = 0;
  dispatch_sync(dispatch_get_global_queue(0, 0), ^{ n++; });
  dispatch_queue_t queue = dispatch_queue_create("calls", DISPATCH_QUEUE_SERIAL);
  dispatch_group_t group = dispatch_group_create();
  dispatch_semaphore_t semaphore = dispatch_semaphore_create(0);
  for (int i = 0; i < 100; i++)
    dispatch_group_async(group, queue, ^{ n++; });
  dispatch_group_notify(group, queue, ^{ dispatch_semaphore_signal(semaphore); });
  dispatch_semaphore_wait(semaphore, DISPATCH_TIME_FOREVER);
  dispatch_block_t work = dispatch_block_create(0, ^{ n++; });
  dispatch_async(queue, work);
  dispatch_block_wait(work, DISPATCH_TIME_FOREVER);
  Owner* owner = [Owner new];
  owner.queue = queue;
  owner.group = group;
  owner.semaphore = semaphore;
  owner.source = dispatch_source_create(DISPATCH_SOURCE_TYPE_DATA_ADD, 0, 0, owner.queue);
  dispatch_source_set_event_handler(owner.source, ^{ dispatch_semaphore_signal(owner.semaphore); });
  dispatch_resume(owner.source);
  dispatch_source_merge_data(owner.source, 1);
  dispatch_semaphore_wait(owner.semaphore, DISPATCH_TIME_FOREVER);
  dispatch_source_cancel(owner.source);
  owner.source = nil;
  @synchronized(queue) {
    n++;
  }
  printf("calls %d\n", n);
}

// The object goes away with its last reference, whoever holds it, and only then.
static void lifetime(void) {
  dispatch_semaphore_t done = dispatch_semaphore_create(0);
  __weak dispatch_queue_t weak;
  Owner* owner = [Owner new];
  @autoreleasepool {
    dispatch_queue_t queue = dispatch_queue_create("life", NULL);
    dispatch_set_context(queue, (__bridge void*)done);
    dispatch_set_finalizer_f(queue, finalizer);
    objc_setAssociatedObject(queue, &key, [Probe new], OBJC_ASSOCIATION_RETAIN);
    weak = queue;
    owner.queue = queue;
    owner.weakQueue = queue;
    void* more = (__bridge_retained void*)queue;
    (void)(__bridge_transfer id)more;
  }
  @autoreleasepool { // reading a weak variable may autorelease the object
    printf("held: weak %d %d, finalized %d, associated %d\n", weak != nil, owner.weakQueue != nil, finalized, deallocs);
    owner.queue = nil;
  }
  dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
  printf("gone: weak %d %d, finalized %d, associated %d\n", weak != nil, owner.weakQueue != nil, finalized, deallocs);
}

int main(void) {
  @autoreleasepool {
    classes();
    calls();
    lifetime();
    os_log_t log = os_log_create("org.example", "test");
    os_log(log, "message");
    os_log_t same = log;
    log = OS_LOG_DEFAULT;
    printf("log %d\n", same != nil && log != nil);
  }
  printf("end\n");
  return 0;
}
//--- objc-dispatch.expected
serial: OS_dispatch_queue_serial OS_dispatch_queue OS_dispatch_object OS_object
concurrent: OS_dispatch_queue_concurrent OS_dispatch_queue OS_dispatch_object OS_object
global: OS_dispatch_queue_global OS_dispatch_queue OS_dispatch_object OS_object
main: OS_dispatch_queue_main OS_dispatch_queue_serial OS_dispatch_queue OS_dispatch_object OS_object
attr: OS_dispatch_queue_attr OS_dispatch_object OS_object
group: OS_dispatch_group OS_dispatch_object OS_object
semaphore: OS_dispatch_semaphore OS_dispatch_object OS_object
source: OS_dispatch_source OS_dispatch_object OS_object
data: OS_dispatch_data
empty: OS_dispatch_data_empty OS_dispatch_data
log: OS_os_log OS_object
kind 1 0, member 1, protocol 1 0, class 1
equal 1 0, hash 1
calls 103
held: weak 1 1, finalized 0, associated 0
gone: weak 0 0, finalized 1, associated 1
log 1
end
