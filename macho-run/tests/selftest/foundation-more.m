// Foundation of OPTLIBS=foundation beyond the basic classes: files, JSON, property lists, NSInvocation, key-value
// observing, the run loop, threads, operation queues, notifications, dates, URLs, predicates and archives.
#import <Foundation/Foundation.h>
#include <sched.h>
#define P(...) printf("%s\n", [[NSString stringWithFormat:__VA_ARGS__] UTF8String])
#define T(name, ...) @try { __VA_ARGS__; } @catch (NSException *e) { P(@"%s FAILS: %@", name, e.reason); }
@interface Obs : NSObject @property int value; - (void)tick:(NSTimer*)t; - (int)add:(int)a to:(int)b; @end
@implementation Obs
- (void)tick:(NSTimer*)t { P(@"tick"); }
- (int)add:(int)a to:(int)b { return a+b; }
- (void)observeValueForKeyPath:(NSString*)k ofObject:(id)o change:(NSDictionary*)c context:(void*)x { P(@"kvo %@ %@", k, c[NSKeyValueChangeNewKey]); }
@end
// Two threads add to a number under a lock and yield in between, then hand over a value through a condition.
static void lockTest(void) {
  NSLock *lock = [NSLock new];
  NSCondition *condition = [NSCondition new];
  __block int number = 0, value = 0, done = 0;
  void (^add)(void) = ^{
    for (int i = 0; i < 200; i++) {
      [lock lock];
      int seen = number;
      sched_yield();
      number = seen + 1;
      [lock unlock];
    }
    [condition lock];
    done++;
    [condition signal];
    [condition unlock];
  };
  [[[NSThread alloc] initWithBlock:add] start];
  [[[NSThread alloc] initWithBlock:add] start];
  [condition lock];
  while (done < 2)
    [condition wait];
  [condition unlock];
  P(@"lock %d", number);
  [[[NSThread alloc] initWithBlock:^{
    [condition lock];
    value = 42;
    [condition signal];
    [condition unlock];
  }] start];
  [condition lock];
  while (!value)
    [condition wait];
  [condition unlock];
  P(@"condition %d", value);
}
int main(int argc, char **argv){ setvbuf(stdout,0,_IONBF,0); @autoreleasepool {
  T("file", NSFileManager *fm=[NSFileManager defaultManager]; NSError *err=nil;
    P(@"mkdir %d", [fm createDirectoryAtPath:@"fmdir" withIntermediateDirectories:YES attributes:nil error:&err]);
    P(@"write %d", [@"content\nline2\n" writeToFile:@"fmdir/f.txt" atomically:YES encoding:NSUTF8StringEncoding error:&err]);
    P(@"read %@", [NSString stringWithContentsOfFile:@"fmdir/f.txt" encoding:NSUTF8StringEncoding error:&err]);
    P(@"exists %d list %@", [fm fileExistsAtPath:@"fmdir/f.txt"], [[fm contentsOfDirectoryAtPath:@"fmdir" error:&err] componentsJoinedByString:@","]);
    P(@"size %@", [[fm attributesOfItemAtPath:@"fmdir/f.txt" error:&err] objectForKey:NSFileSize]);
    // One call per statement: the order of evaluation of arguments is not defined.
    BOOL copied = [fm copyItemAtPath:@"fmdir/f.txt" toPath:@"fmdir/g.txt" error:&err];
    BOOL moved = [fm moveItemAtPath:@"fmdir/g.txt" toPath:@"fmdir/h.txt" error:&err];
    P(@"cp %d mv %d, content %d, source %d %d", copied, moved, [[NSString stringWithContentsOfFile:@"fmdir/h.txt" encoding:NSUTF8StringEncoding error:&err] isEqualToString:@"content\nline2\n"],
      [fm fileExistsAtPath:@"fmdir/f.txt"], [fm fileExistsAtPath:@"fmdir/g.txt"]);
    BOOL removed = [fm removeItemAtPath:@"fmdir" error:&err];
    P(@"rm %d %d", removed, [fm fileExistsAtPath:@"fmdir"]))
  T("path", P(@"%@ %@ %@ %@", [@"/a/b/c.txt" lastPathComponent], [@"/a/b/c.txt" pathExtension], [@"/a/b" stringByAppendingPathComponent:@"d"], [@"/a/b/c" stringByDeletingLastPathComponent]))
  T("json", NSData *j=[@"{\"a\":[1,2.5,true,null,\"s\"]}" dataUsingEncoding:4]; id o=[NSJSONSerialization JSONObjectWithData:j options:0 error:NULL]; P(@"%lu %@ %d", [o[@"a"] count], o[@"a"][4], o[@"a"][3] == [NSNull null]);
    NSData *w=[NSJSONSerialization dataWithJSONObject:@{@"k":@[@1,@YES,@"x"]} options:0 error:NULL]; P(@"%@", [[NSString alloc] initWithData:w encoding:4]))
  T("plist", NSData *d=[NSPropertyListSerialization dataWithPropertyList:@{@"x":@1} format:NSPropertyListXMLFormat_v1_0 options:0 error:NULL]; P(@"%@", [[NSString alloc] initWithData:d encoding:4]);
    P(@"%@", [NSPropertyListSerialization propertyListWithData:d options:0 format:NULL error:NULL][@"x"]))
  T("procinfo", NSProcessInfo *pi=[NSProcessInfo processInfo]; P(@"%@ args %lu", pi.processName, (unsigned long)pi.arguments.count))
  T("invocation", Obs *o=[Obs new]; NSMethodSignature *s=[o methodSignatureForSelector:@selector(add:to:)]; P(@"args %lu ret %s", s.numberOfArguments, s.methodReturnType);
    NSInvocation *i=[NSInvocation invocationWithMethodSignature:s]; i.selector=@selector(add:to:); int a=2,b=3,r=0; [i setArgument:&a atIndex:2]; [i setArgument:&b atIndex:3]; [i invokeWithTarget:o]; [i getReturnValue:&r]; P(@"invoke %d", r))
  T("kvo", Obs *o=[Obs new]; [o addObserver:o forKeyPath:@"value" options:NSKeyValueObservingOptionNew context:NULL]; o.value=5; [o removeObserver:o forKeyPath:@"value"])
  T("timer", Obs *o=[Obs new]; [NSTimer scheduledTimerWithTimeInterval:0.01 target:o selector:@selector(tick:) userInfo:nil repeats:NO]; [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.1]]; P(@"ran"))
  T("thread", __block int x=0; NSThread *t=[[NSThread alloc] initWithBlock:^{ x=1; }]; [t start]; while(!t.finished) [NSThread sleepForTimeInterval:0.01]; P(@"thread %d", x))
  T("opqueue", NSOperationQueue *q=[NSOperationQueue new]; __block int y=0; [q addOperationWithBlock:^{ y=2; }]; [q waitUntilAllOperationsAreFinished]; P(@"op %d", y))
  T("lock", lockTest())
  T("notify", [[NSNotificationCenter defaultCenter] addObserverForName:@"N" object:nil queue:nil usingBlock:^(NSNotification *n){ P(@"note %@", n.name); }]; [[NSNotificationCenter defaultCenter] postNotificationName:@"N" object:nil])
  T("date", NSDate *d=[NSDate dateWithTimeIntervalSince1970:0]; P(@"%@ %.0f", d, d.timeIntervalSinceReferenceDate))
  T("url", NSURL *u=[NSURL URLWithString:@"http://h.example:8/p/q?x=1#f"]; P(@"%@ %@ %@ %@ %@", u.scheme, u.host, u.port, u.path, u.query); NSURLComponents *c=[NSURLComponents componentsWithURL:u resolvingAgainstBaseURL:NO]; P(@"%@ %@", c.host, c.queryItems.firstObject.value))
  T("scanner", NSScanner *s=[NSScanner scannerWithString:@"12 abc"]; int v=0; [s scanInt:&v]; P(@"scan %d %@", v, [[@"  x y " stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]] uppercaseString]))
  T("sort", P(@"%@", [[[@[@{@"n":@2},@{@"n":@1}] sortedArrayUsingDescriptors:@[[NSSortDescriptor sortDescriptorWithKey:@"n" ascending:YES]]] valueForKey:@"n"] componentsJoinedByString:@","]))
  T("predicate", P(@"%@", [[@[@1,@5,@9] filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"SELF > %d", 3]] componentsJoinedByString:@","]))
  T("archive", NSData *d=[NSKeyedArchiver archivedDataWithRootObject:@[@"a",@2]]; P(@"%@", [[NSKeyedUnarchiver unarchiveObjectWithData:d] componentsJoinedByString:@","]))
  T("uuid", P(@"%lu", [NSUUID UUID].UUIDString.length))
  T("handle", [[NSFileHandle fileHandleWithStandardOutput] writeData:[@"via handle\n" dataUsingEncoding:4]])
  T("localized", P(@"%lu %@", [@"ABC" rangeOfString:@"b" options:NSCaseInsensitiveSearch].location, [[@[@"b",@"A"] sortedArrayUsingSelector:@selector(localizedCaseInsensitiveCompare:)] componentsJoinedByString:@","]))
  P(@"end");
} return 0; }
