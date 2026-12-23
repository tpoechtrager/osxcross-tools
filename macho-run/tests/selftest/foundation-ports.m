/* NSPort, NSMachPort, NSPortMessage and NSRunLoop with ports, and performSelector on other threads. The output is
   that of macOS 27 (foundation-ports.expected). */
#import <Foundation/Foundation.h>
#include <mach/mach.h>
#include <sys/resource.h>
#include <unistd.h>

#define P(...) (printf("%s\n", [[NSString stringWithFormat:__VA_ARGS__] UTF8String]))

static int notes;

@interface Handler : NSObject <NSPortDelegate, NSMachPortDelegate>
@property int messages;
@property int raw;
@property BOOL onMain;
@property(strong) NSPort* replyPort;
@property(strong) NSArray* parts;
@property unsigned msgid;
@end
@implementation Handler
- (void)handlePortMessage:(NSPortMessage*)m {
  self.messages++;
  self.msgid = [(id)m msgid];
  self.parts = [(NSPortMessage*)m components];
  self.replyPort = [(id)m sendPort];
  self.onMain = [NSThread isMainThread];
}
@end
@interface RawHandler : NSObject <NSMachPortDelegate>
@property int value;
@end
@implementation RawHandler
- (void)handleMachMessage:(void*)msg {
  self.value += ((mach_msg_header_t*)msg)->msgh_id;
}
@end

static unsigned type_of(mach_port_t p) {
  mach_port_type_t t = 0;
  return mach_port_type(mach_task_self(), p, &t) ? 0 : t & 0x1f0000;
}

static kern_return_t send_id(mach_port_t p, int id) {
  mach_msg_header_t h = {0};
  h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
  h.msgh_size = sizeof h;
  h.msgh_remote_port = p;
  h.msgh_id = id;
  return mach_msg(&h, MACH_SEND_MSG | MACH_SEND_TIMEOUT, sizeof h, 0, 0, 0, 0);
}

static BOOL run(double s) {
  return [[NSRunLoop currentRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:s]];
}

static NSString* exception_of(void (^b)(void)) {
  @try {
    b();
  } @catch (NSException* e) {
    return e.name;
  }
  return @"none";
}

@interface Worker : NSObject
@property(strong) NSPort* port;
@property(strong) NSThread* thread;
@property BOOL stop;
@property int value;
@end
@implementation Worker
- (void)main:(NSConditionLock*)lock {
  @autoreleasepool {
    self.port = [NSMachPort port];
    [[NSRunLoop currentRunLoop] addPort:self.port forMode:NSDefaultRunLoopMode];
    [lock lock];
    [lock unlockWithCondition:1];
    while (!self.stop)
      run(20);
    [lock lock];
    [lock unlockWithCondition:2];
  }
}
- (void)add:(NSNumber*)n {
  self.value += n.intValue;
}
- (void)finish {
  self.stop = YES;
}
- (void)onMain:(NSNumber*)n {
  self.value += [NSThread isMainThread] ? n.intValue : 1000;
}
@end

static void basics(void) {
  NSPort* port = [NSPort port];
  P(@"NSPort port: %@ valid %d", [port class], port.valid);
  P(@"alloc init: %@", [[[NSPort alloc] init] class]);
  P(@"NSMachPort port: %@", [[NSMachPort port] class]);
  uint32_t p = [(NSMachPort*)port machPort];
  P(@"rights %#x", type_of(p));
  NSPort* same = [NSMachPort portWithMachPort:p];
  P(@"same port: same object %d equal %d reserved %lu", same == port, [same isEqual:port],
    (unsigned long)port.reservedSpaceLength);

  Handler* h = [Handler new];
  port.delegate = h;
  P(@"delegate %d", port.delegate == h);
  [[NSRunLoop currentRunLoop] addPort:port forMode:NSDefaultRunLoopMode];
  P(@"nothing to do: run %d messages %d", run(0.02), h.messages);

  NSPort* reply = [NSMachPort port];
  NSMutableArray* parts =
    [@[ [@"abc" dataUsingEncoding:NSUTF8StringEncoding], [NSData data], reply ] mutableCopy];
  NSPortMessage* m = [[NSPortMessage alloc] initWithSendPort:port receivePort:reply components:parts];
  m.msgid = 42;
  P(@"send %d", [m sendBeforeDate:[NSDate dateWithTimeIntervalSinceNow:20]]);
  P(@"run %d messages %d id %u parts %lu main %d", run(20), h.messages, h.msgid, (unsigned long)h.parts.count, h.onMain);
  P(@"parts '%@' %lu, reply port same %d, part port same %d",
    [[NSString alloc] initWithData:h.parts[0] encoding:NSUTF8StringEncoding], (unsigned long)[h.parts[1] length],
    h.replyPort == reply, h.parts[2] == reply);

  h.replyPort = nil;
  P(@"no reply port: %d", [port sendBeforeDate:[NSDate dateWithTimeIntervalSinceNow:20] msgid:7 components:nil
                                         from:nil reserved:0]);
  P(@"run %d messages %d id %u parts %lu reply port %d", run(20), h.messages, h.msgid, (unsigned long)h.parts.count,
    h.replyPort != nil);

  NSMutableData* big = [NSMutableData dataWithLength:200000];
  memset(big.mutableBytes, 'z', big.length);
  parts = [@[ big ] mutableCopy];
  P(@"big: %d", [port sendBeforeDate:[NSDate dateWithTimeIntervalSinceNow:20] components:parts from:nil reserved:0]);
  P(@"run %d same %d", run(20), [h.parts[0] isEqual:big]);

  /* The queue is full after some messages; nobody receives. */
  NSPort* full = [NSMachPort port];
  __block int sent = 0;
  __block BOOL ok = YES;
  NSString* e = exception_of(^{
    while (sent < 5000 && ok)
      if ((ok = [full sendBeforeDate:[NSDate dateWithTimeIntervalSinceNow:0.02] components:nil from:nil reserved:0]))
        sent++;
  });
  P(@"full queue: sent %d ok %d exception %@", sent, ok, e);
  [full invalidate];

  id token = [[NSNotificationCenter defaultCenter] addObserverForName:NSPortDidBecomeInvalidNotification object:port
                                                                queue:nil usingBlock:^(NSNotification* n) {
    P(@"notification: valid %d", [(NSPort*)n.object isValid]);
    notes++;
  }];
  [port invalidate];
  P(@"invalidated: valid %d notifications %d rights %#x", port.valid, notes, type_of(p));
  [port invalidate];
  P(@"again: notifications %d", notes);
  P(@"run %d", run(0.01));
  e = exception_of(^{
    ok = [port sendBeforeDate:[NSDate dateWithTimeIntervalSinceNow:0.02] components:nil from:nil reserved:0];
  });
  P(@"send to an invalid port: %d exception %@", ok, e);
  e = exception_of(^{
    [[NSRunLoop currentRunLoop] addPort:port forMode:NSDefaultRunLoopMode];
    [[NSRunLoop currentRunLoop] removePort:port forMode:NSDefaultRunLoopMode];
  });
  P(@"add an invalid port: exception %@", e);
  [[NSNotificationCenter defaultCenter] removeObserver:token];
  P(@"port 0: %d", [NSMachPort portWithMachPort:0] != nil);
}

static void own_ports(void) {
  mach_port_t p;
  RawHandler* h = [RawHandler new];
  __block int died = 0;

  for (int options = 0; options < 4; options++) {
    @autoreleasepool {
      mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &p);
      mach_port_insert_right(mach_task_self(), p, p, MACH_MSG_TYPE_MAKE_SEND);
      NSMachPort* port = [[NSMachPort alloc] initWithMachPort:p options:options];
      port.delegate = h;
      [port scheduleInRunLoop:[NSRunLoop currentRunLoop] forMode:NSDefaultRunLoopMode];
      send_id(p, 1 << options);
      BOOL r = run(20);
      [port removeFromRunLoop:[NSRunLoop currentRunLoop] forMode:NSDefaultRunLoopMode];
      P(@"options %d: run %d value %d", options, r, h.value);
      [port invalidate];
    }
    for (int i = 0; i < 100 && options && type_of(p) != (options == 1 ? 0x20000 : options == 2 ? 0x10000 : 0); i++)
      usleep(1000);
    P(@"rights after invalidate %#x", type_of(p));
    if (type_of(p) & 0x20000)
      mach_port_mod_refs(mach_task_self(), p, MACH_PORT_RIGHT_RECEIVE, -1);
    if (type_of(p))
      mach_port_deallocate(mach_task_self(), p);
  }

  mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &p);
  mach_port_insert_right(mach_task_self(), p, p, MACH_MSG_TYPE_MAKE_SEND);
  NSMachPort* port = [[NSMachPort alloc] initWithMachPort:p options:NSMachPortDeallocateNone];
  id token = [[NSNotificationCenter defaultCenter] addObserverForName:NSPortDidBecomeInvalidNotification object:port
                                                                queue:nil usingBlock:^(NSNotification* n) {
    died++;
  }];
  mach_port_mod_refs(mach_task_self(), p, MACH_PORT_RIGHT_RECEIVE, -1);
  for (int i = 0; i < 200 && !died; i++)
    run(0.05), usleep(1000);
  P(@"port died: notifications %d valid %d", died, port.valid);
  [[NSNotificationCenter defaultCenter] removeObserver:token];
  mach_port_deallocate(mach_task_self(), p);
}

static void released(void) {
  mach_port_t p;
  @autoreleasepool {
    NSMachPort* port = [[NSMachPort alloc] init];
    p = port.machPort;
    port = nil;
  }
  for (int i = 0; i < 1000 && type_of(p); i++)
    usleep(1000);
  P(@"released: rights %#x", type_of(p));

  for (int i = 0; i < 300; i++)
    @autoreleasepool {
      NSPort* a = [NSMachPort port];
      [[NSRunLoop currentRunLoop] addPort:a forMode:NSDefaultRunLoopMode];
      [a sendBeforeDate:[NSDate dateWithTimeIntervalSinceNow:1] components:nil from:a reserved:0];
      if (!run(20))
        P(@"run %d failed", i);
      [[NSRunLoop currentRunLoop] removePort:a forMode:NSDefaultRunLoopMode];
      [a invalidate];
    }
  P(@"300 ports");
}

static void threads(void) {
  Worker* w = [Worker new];
  NSConditionLock* lock = [[NSConditionLock alloc] initWithCondition:0];
  w.thread = [[NSThread alloc] initWithTarget:w selector:@selector(main:) object:lock];
  [w.thread start];
  [lock lockWhenCondition:1];
  [lock unlock];
  [w performSelector:@selector(add:) onThread:w.thread withObject:@1 waitUntilDone:YES];
  P(@"on the thread: %d", w.value);
  struct rusage a, b;
  getrusage(RUSAGE_SELF, &a);
  usleep(500000);
  getrusage(RUSAGE_SELF, &b);
  P(@"idle %d", (b.ru_utime.tv_sec - a.ru_utime.tv_sec + b.ru_stime.tv_sec - a.ru_stime.tv_sec) * 1000000L +
      b.ru_utime.tv_usec - a.ru_utime.tv_usec + b.ru_stime.tv_usec - a.ru_stime.tv_usec < 200000 &&
      b.ru_nvcsw - a.ru_nvcsw < 50);
  for (int i = 0; i < 100; i++)
    [w performSelector:@selector(add:) onThread:w.thread withObject:@1 waitUntilDone:i % 10 == 9];
  P(@"100 more: %d", w.value);
  [w performSelector:@selector(finish) onThread:w.thread withObject:nil waitUntilDone:NO];
  [lock lockWhenCondition:2];
  [lock unlock];

  w.value = 0;
  [NSThread detachNewThreadWithBlock:^{
    [w performSelectorOnMainThread:@selector(onMain:) withObject:@5 waitUntilDone:YES];
    [[NSOperationQueue mainQueue] addOperationWithBlock:^{
      w.value += 10;
      w.stop = NO;
    }];
  }];
  for (int i = 0; i < 400 && w.stop; i++)
    [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
  P(@"on the main thread: %d", w.value);
}

int main(void) {
  setvbuf(stdout, 0, _IOLBF, 0);
  @autoreleasepool {
    basics();
    own_ports();
    released();
    threads();
  }
  puts("done");
  return 0;
}
