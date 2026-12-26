//--- foundation-dispatch.m
// Dispatch objects with Foundation, compiled with ARC: collections, descriptions, CFRetain, NSOperationQueue and
// dispatch_data as NSData.
#import <Foundation/Foundation.h>
#include <stdatomic.h>

static atomic_int finalized;

static void finalizer(void* context) {
  finalized++;
  dispatch_semaphore_signal((__bridge dispatch_semaphore_t)context);
}

int main(void) {
  dispatch_semaphore_t done = dispatch_semaphore_create(0);
  __weak dispatch_queue_t weak;
  @autoreleasepool {
    dispatch_queue_t queue = dispatch_queue_create("org.example.queue", NULL);
    dispatch_set_context(queue, (__bridge void*)done);
    dispatch_set_finalizer_f(queue, finalizer);
    weak = queue;
    printf("%s\n", [queue description].UTF8String);
    printf("%s\n", [NSString stringWithFormat:@"%@", dispatch_get_main_queue()].UTF8String);
    printf("%s\n", [dispatch_get_global_queue(0, 0) description].UTF8String);
    printf("debug %d\n", [[queue debugDescription] hasPrefix:@"<OS_dispatch_queue_serial: org.example.queue[0x"]);
    printf("group %d\n", [[dispatch_group_create() description] hasPrefix:@"<OS_dispatch_group: 0x"]);
    NSArray* array = @[queue, dispatch_group_create(), dispatch_get_main_queue(), done];
    NSSet* set = [NSSet setWithArray:array];
    NSDictionary* dictionary = @{@"queue" : queue, @"data" : dispatch_data_empty};
    printf("array %lu %d, set %d, dictionary %d\n", (unsigned long)array.count, [array containsObject:queue],
           [set containsObject:queue], dictionary[@"queue"] == queue);
    CFRetain((__bridge CFTypeRef)queue);
    CFRelease((__bridge CFTypeRef)queue);
    NSOperationQueue* operations = [NSOperationQueue new];
    operations.underlyingQueue = queue;
    __block int n = 0;
    for (int i = 0; i < 10; i++)
      [operations addOperationWithBlock:^{ n++; }];
    [operations waitUntilAllOperationsAreFinished];
    printf("operations %d, underlying %d, main %d\n", n, operations.underlyingQueue == queue,
           [NSOperationQueue mainQueue].underlyingQueue == dispatch_get_main_queue());
  }
  dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
  printf("gone %d, finalized %d\n", weak == nil, finalized);
  @autoreleasepool {
    dispatch_data_t half = dispatch_data_create("hello", 5, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
    NSData* data = (NSData*)dispatch_data_create_concat(half, half);
    NSData* plain = [NSData dataWithBytes:"hellohello" length:10];
    printf("data %d %lu %.10s\n", [data isKindOfClass:[NSData class]], (unsigned long)data.length, (const char*)data.bytes);
    printf("equal %d %d, hash %d\n", [data isEqual:plain], [plain isEqual:data], data.hash == plain.hash);
    NSMutableData* copy = [data mutableCopy];
    [copy appendData:data];
    NSData* part = [data subdataWithRange:NSMakeRange(3, 4)];
    printf("copy %d, mutable %lu, part %.4s\n", [[data copy] isEqual:data], (unsigned long)copy.length, (const char*)part.bytes);
    printf("string %s\n", [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding].UTF8String);
    printf("CFData %ld, empty %lu\n", (long)CFDataGetLength((__bridge CFDataRef)data),
           (unsigned long)((NSData*)dispatch_data_empty).length);
  }
  return 0;
}
//--- foundation-dispatch.expected
<OS_dispatch_queue_serial: org.example.queue>
<OS_dispatch_queue_main: com.apple.main-thread>
<OS_dispatch_queue_global: com.apple.root.default-qos>
debug 1
group 1
array 4 1, set 1, dictionary 1
operations 10, underlying 1, main 1
gone 1, finalized 1
data 1 10 hellohello
equal 1 1, hash 1
copy 1, mutable 20, part lohe
string hellohello
CFData 10, empty 0
