//--- foundation-limits.m
// Foundation of OPTLIBS=foundation where it differs from macOS or has code of its own: what needs ICU raises, dates
// out of range, unrecognized messages with a large result, archiving of pointer collections and text checking
// results, run loops that other threads run at the same time and end with their thread.
#import <Foundation/Foundation.h>
#include <math.h>
#include <pthread.h>

#define P(...) printf("%s\n", [[NSString stringWithFormat:__VA_ARGS__] UTF8String])

struct Big {
  long a, b, c, d;
};
@protocol Unknown
- (struct Big)big;
@end

static void raises(const char* what, void (^block)(void)) {
  @try {
    block();
    P(@"%s: no exception", what);
  } @catch (NSException* e) {
    P(@"%s: %@ %d", what, e.name, [e.reason containsString:@"ICU"]);
  }
}

static int releasedSources;
static const void* retainSource(const void* info) {
  return info;
}
static void releaseSource(const void* info) {
  __atomic_add_fetch(&releasedSources, 1, __ATOMIC_SEQ_CST);
}

// A thread whose run loop has a source: it goes away with the run loop, when the thread ends.
static void* withRunLoop(void* arg) {
  CFRunLoopSourceContext context = {0, (void*)1, retainSource, releaseSource};
  CFRunLoopSourceRef source = CFRunLoopSourceCreate(NULL, 0, &context);
  CFRunLoopAddSource(CFRunLoopGetCurrent(), source, kCFRunLoopDefaultMode);
  CFRelease(source);
  return 0;
}

// Run loops with timeouts that expire while other threads are in their run loops.
static void* shortRuns(void* arg) {
  @autoreleasepool {
    CFRunLoopSourceContext context = {0};
    CFRunLoopSourceRef source = CFRunLoopSourceCreate(NULL, 0, &context);
    CFRunLoopAddSource(CFRunLoopGetCurrent(), source, kCFRunLoopDefaultMode);
    int timedOut = 0;
    for (int i = 0; i < 100; i++)
      timedOut += CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.0002 * (i % 4), false) == kCFRunLoopRunTimedOut;
    CFRunLoopSourceInvalidate(source);
    CFRelease(source);
    return (void*)(long)timedOut;
  }
}

int main(void) {
  setvbuf(stdout, 0, _IONBF, 0);
  @autoreleasepool {
    NSDateFormatter* dates = [NSDateFormatter new];
    dates.dateFormat = @"yyyy";
    raises("date formatter", ^{
      [dates stringFromDate:[NSDate date]];
    });
    raises("date parser", ^{
      [dates dateFromString:@"2000"];
    });
    NSNumberFormatter* numbers = [NSNumberFormatter new];
    numbers.numberStyle = NSNumberFormatterDecimalStyle;
    raises("number formatter", ^{
      [numbers stringFromNumber:@5];
    });
    raises("number parser", ^{
      [numbers numberFromString:@"5"];
    });
    raises("number property", ^{
      [numbers decimalSeparator];
    });

    P(@"%@", [NSDate dateWithTimeIntervalSince1970:-1]);
    P(@"%@", [NSDate dateWithTimeIntervalSince1970:1e300]);
    P(@"%@", [NSDate dateWithTimeIntervalSince1970:NAN]);

    @try {
      (void)[(id<Unknown>)[NSObject new] big];
    } @catch (NSException* e) {
      P(@"large result: %@", e.name);
    }

    NSHashTable* table = [NSHashTable hashTableWithOptions:NSPointerFunctionsStrongMemory];
    [table addObject:@"a"];
    [table addObject:@"b"];
    NSMapTable* map = [NSMapTable mapTableWithKeyOptions:NSPointerFunctionsStrongMemory
                                            valueOptions:NSPointerFunctionsStrongMemory];
    [map setObject:@1 forKey:@"one"];
    NSHashTable* tableCopy = [NSKeyedUnarchiver unarchiveObjectWithData:[NSKeyedArchiver archivedDataWithRootObject:table]];
    NSMapTable* mapCopy = [NSKeyedUnarchiver unarchiveObjectWithData:[NSKeyedArchiver archivedDataWithRootObject:map]];
    P(@"hash table %lu %d, map table %lu %@", tableCopy.count, [tableCopy containsObject:@"b"], mapCopy.count,
      [mapCopy objectForKey:@"one"]);
    // A weak member survives if the archive has the object anyway.
    NSDate* kept = [NSDate dateWithTimeIntervalSince1970:5];
    NSHashTable* weak = [NSHashTable hashTableWithOptions:NSPointerFunctionsWeakMemory];
    [weak addObject:kept];
    NSArray* both = [NSKeyedUnarchiver unarchiveObjectWithData:[NSKeyedArchiver archivedDataWithRootObject:@[kept, weak]]];
    P(@"weak table %lu %d", [both[1] count], [both[1] anyObject] == both[0]);
    @try {
      [NSKeyedArchiver archivedDataWithRootObject:[NSHashTable hashTableWithOptions:NSPointerFunctionsOpaqueMemory]];
    } @catch (NSException* e) {
      P(@"opaque table: %@", e.name);
    }

    NSTextCheckingResult* link = [NSTextCheckingResult linkCheckingResultWithRange:NSMakeRange(3, 4)
                                                                               URL:[NSURL URLWithString:@"http://h/"]];
    NSTextCheckingResult* linkCopy = [NSKeyedUnarchiver unarchiveObjectWithData:[NSKeyedArchiver archivedDataWithRootObject:link]];
    P(@"link %lu %lu %@", linkCopy.range.location, linkCopy.range.length, linkCopy.URL.absoluteString);

    pthread_t threads[4];
    pthread_create(&threads[0], 0, withRunLoop, 0);
    pthread_join(threads[0], 0);
    P(@"run loop of a thread released: %d", releasedSources);

    for (int i = 0; i < 4; i++)
      pthread_create(&threads[i], 0, shortRuns, 0);
    long timedOut = 0;
    for (int i = 0; i < 4; i++) {
      void* result;
      pthread_join(threads[i], &result);
      timedOut += (long)result;
    }
    P(@"short runs %ld", timedOut);

    // (A weak reference to a block that has been freed is not cleared, with or without Foundation.)
    __block int calls = 0;
    void (^strong)(void) = ^{
      calls++;
    };
    __weak void (^block)(void) = strong;
    void (^loaded)(void) = block;
    loaded();
    P(@"weak block %d", calls);
  }
  return 0;
}
//--- foundation-limits.expected
date formatter: NSGenericException 1
date parser: NSGenericException 1
number formatter: NSGenericException 1
number parser: NSGenericException 1
number property: NSGenericException 1
1969-12-31 23:59:59 +0000
(date out of range)
(date out of range)
large result: NSInvalidArgumentException
hash table 2 1, map table 1 1
weak table 1 1
opaque table: NSInvalidArgumentException
link 3 4 http://h/
run loop of a thread released: 1
short runs 400
weak block 1
