/* CFMachPort and CFMessagePort in the run loop, timers and blocks next to them, the main dispatch queue in the run
   loop, and a run loop that sleeps. The output is that of macOS 27 (cf-ports.expected). */
#include <CoreFoundation/CoreFoundation.h>
#include <dispatch/dispatch.h>
#include <mach/mach.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#define P printf

typedef struct {
  mach_msg_header_t h;
  int value;
} msg_t;

static int sum, calls, invalid;
static CFIndex got_size;

static kern_return_t send_value(mach_port_t p, int value) {
  msg_t m;
  memset(&m, 0, sizeof m);
  m.h.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
  m.h.msgh_size = sizeof m;
  m.h.msgh_remote_port = p;
  m.h.msgh_id = 100;
  m.value = value;
  return mach_msg(&m.h, MACH_SEND_MSG | MACH_SEND_TIMEOUT, sizeof m, 0, 0, 0, 0);
}

static unsigned type_of(mach_port_t p) {
  mach_port_type_t t = 0;
  return mach_port_type(mach_task_self(), p, &t) ? 0 : t & 0x1f0000;
}

static void port_cb(CFMachPortRef port, void* msg, CFIndex size, void* info) {
  (void)port;
  sum += ((msg_t*)msg)->value * *(int*)info;
  got_size = size;
  calls++;
  CFRunLoopStop(CFRunLoopGetCurrent());
}

static void invalid_cb(CFMachPortRef port, void* info) {
  P("invalidation callback: valid %d info %d main %d\n", CFMachPortIsValid(port), info ? *(int*)info : -1,
    pthread_main_np());
  invalid++;
}

static SInt32 run(double seconds) {
  return CFRunLoopRunInMode(kCFRunLoopDefaultMode, seconds, 0);
}

static void* send_later(void* p) {
  usleep(30000);
  send_value((mach_port_t)(uintptr_t)p, 4);
  return 0;
}

static void mach_ports(void) {
  int factor = 1;
  Boolean free_info = 9;
  CFMachPortContext ctx = {0, &factor, 0, 0, 0}, got;
  CFMachPortRef port = CFMachPortCreate(0, port_cb, &ctx, &free_info);
  mach_port_t p = CFMachPortGetPort(port);

  P("created: %d free info %d valid %d rights %#x\n", port != 0, free_info, CFMachPortIsValid(port), type_of(p));
  CFMachPortGetContext(port, &got);
  CFMachPortRef same = CFMachPortCreateWithPort(0, p, port_cb, &ctx, &free_info);
  P("context %d, same port %d free info %d\n", got.info == &factor, same == port, free_info);
  CFRelease(same);
  CFMachPortSetInvalidationCallBack(port, invalid_cb);
  P("callback set %d\n", CFMachPortGetInvalidationCallBack(port) == invalid_cb);

  CFRunLoopSourceRef src = CFMachPortCreateRunLoopSource(0, port, 0);
  CFRunLoopAddSource(CFRunLoopGetCurrent(), src, kCFRunLoopCommonModes);
  send_value(p, 1);
  send_value(p, 2);
  SInt32 r = run(20);
  P("queued before: run %d sum %d size %d\n", (int)r, sum, (int)got_size);
  r = run(20);
  P("next: run %d sum %d\n", (int)r, sum);
  pthread_t t;
  pthread_create(&t, 0, send_later, (void*)(uintptr_t)p);
  r = run(20);
  pthread_join(t, 0);
  P("from a thread: run %d sum %d\n", (int)r, sum);
  r = run(0.05);
  P("nothing: run %d sum %d\n", (int)r, sum);
  send_value(p, 8);
  r = CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0, 1);
  P("poll: run %d sum %d\n", (int)r, sum);

  CFMachPortInvalidate(port);
  P("invalidated: valid %d callbacks %d source valid %d\n", CFMachPortIsValid(port), invalid,
    CFRunLoopSourceIsValid(src));
  P("send afterwards: %#x\n", send_value(p, 1));
  r = run(0.01);
  P("run %d calls %d\n", (int)r, calls);
  CFMachPortSetInvalidationCallBack(port, invalid_cb);
  CFRelease(src);
  CFRelease(port);

  /* A port of the program: its receive right goes away under the CFMachPort. */
  mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &p);
  mach_port_insert_right(mach_task_self(), p, p, MACH_MSG_TYPE_MAKE_SEND);
  factor = 10;
  port = CFMachPortCreateWithPort(0, p, port_cb, &ctx, &free_info);
  CFMachPortSetInvalidationCallBack(port, invalid_cb);
  src = CFMachPortCreateRunLoopSource(0, port, 0);
  CFRunLoopAddSource(CFRunLoopGetCurrent(), src, kCFRunLoopDefaultMode);
  send_value(p, 1);
  r = run(20);
  P("own port: run %d sum %d\n", (int)r, sum);
  mach_port_mod_refs(mach_task_self(), p, MACH_PORT_RIGHT_RECEIVE, -1);
  for (int i = 0; i < 200 && invalid < 2; i++)
    run(0.1), usleep(1000);
  P("port died: valid %d callbacks %d source valid %d\n", CFMachPortIsValid(port), invalid, CFRunLoopSourceIsValid(src));
  CFRelease(src);
  CFRelease(port);

  mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &p);
  mach_port_insert_right(mach_task_self(), p, p, MACH_MSG_TYPE_MAKE_SEND);
  port = CFMachPortCreateWithPort(0, p, port_cb, &ctx, 0);
  CFMachPortInvalidate(port);
  CFRelease(port);
  usleep(50000);
  P("own port after the release: rights %#x\n", type_of(p));
  mach_port_mod_refs(mach_task_self(), p, MACH_PORT_RIGHT_RECEIVE, -1);
  mach_port_deallocate(mach_task_self(), p);

  /* The rights that CFMachPortCreate made go away with the last reference. */
  port = CFMachPortCreate(0, port_cb, 0, 0);
  p = CFMachPortGetPort(port);
  CFRelease(port);
  for (int i = 0; i < 2000 && type_of(p); i++)
    usleep(1000);
  P("released: rights %#x\n", type_of(p));
  P("port 0: %d, no port: %d\n", CFMachPortCreateWithPort(0, 0, port_cb, 0, 0) != 0,
    CFMachPortCreateWithPort(0, 0x5503, port_cb, 0, 0) != 0);
}

static CFDataRef message_cb(CFMessagePortRef local, SInt32 id, CFDataRef data, void* info) {
  (void)local;
  P("message %d: '%.*s' info %s\n", (int)id, data ? (int)CFDataGetLength(data) : 0,
    data ? (const char*)CFDataGetBytePtr(data) : "", (const char*)info);
  if (id == 3)
    return 0;
  if (id == 4)
    CFRunLoopStop(CFRunLoopGetCurrent());
  return CFDataCreate(0, (const UInt8*)"answer", 6);
}

static void message_invalid(CFMessagePortRef port, void* info) {
  P("message port invalid: %s valid %d\n", info ? (const char*)info : "-", CFMessagePortIsValid(port));
}

static char port_name[64];

static CFStringRef make_name(void) {
  return CFStringCreateWithCString(0, port_name, kCFStringEncodingUTF8);
}

static SInt32 one_way; /* printed after the join: the server handles the message at the same time */

static void* client_main(void* arg) {
  CFStringRef name = make_name();
  CFMessagePortRef r = CFMessagePortCreateRemote(0, name);
  CFDataRef d = CFDataCreate(0, (const UInt8*)"hello", 5), reply = 0;
  (void)arg;
  if (!r) {
    P("no remote port\n");
    exit(1);
  }
  SInt32 st = CFMessagePortSendRequest(r, 1, d, 20, 20, kCFRunLoopDefaultMode, &reply);
  P("request with reply: %d '%.*s'\n", (int)st, reply ? (int)CFDataGetLength(reply) : 0,
    reply ? (const char*)CFDataGetBytePtr(reply) : "");
  if (reply)
    CFRelease(reply);
  reply = 0;
  st = CFMessagePortSendRequest(r, 3, 0, 20, 20, kCFRunLoopDefaultMode, &reply);
  P("no answer: %d reply %d\n", (int)st, reply != 0);
  one_way = CFMessagePortSendRequest(r, 4, d, 20, 0, 0, 0);
  CFRelease(d);
  CFRelease(r);
  CFRelease(name);
  return 0;
}

static void message_ports(void) {
  snprintf(port_name, sizeof port_name, "at.test.cf-ports.%d", (int)getpid());
  CFStringRef name = make_name();
  CFMessagePortContext ctx = {0, "context", 0, 0, 0};
  Boolean free_info = 9;

  P("unknown remote: %d\n", CFMessagePortCreateRemote(0, name) != 0);
  CFMessagePortRef local = CFMessagePortCreateLocal(0, name, message_cb, &ctx, &free_info);
  P("local: %d free info %d remote %d valid %d\n", local != 0, free_info, CFMessagePortIsRemote(local),
    CFMessagePortIsValid(local));
  P("name: %d\n", CFEqual(CFMessagePortGetName(local), name));
  CFMessagePortRef again = CFMessagePortCreateLocal(0, name, message_cb, &ctx, &free_info);
  P("same name: same object %d free info %d\n", again == local, free_info);
  if (again)
    CFRelease(again);
  CFMessagePortSetInvalidationCallBack(local, message_invalid);
  CFRunLoopSourceRef src = CFMessagePortCreateRunLoopSource(0, local, 0);
  CFRunLoopAddSource(CFRunLoopGetCurrent(), src, kCFRunLoopDefaultMode);
  pthread_t t;
  pthread_create(&t, 0, client_main, 0);
  SInt32 r = run(20);
  pthread_join(t, 0);
  P("one way: %d\n", (int)one_way);
  P("server: run %d\n", (int)r);

  CFMessagePortRef remote = CFMessagePortCreateRemote(0, name);
  P("remote in the same thread: %d is remote %d\n", remote != 0, remote && CFMessagePortIsRemote(remote));
  CFDataRef reply = 0;
  SInt32 st = CFMessagePortSendRequest(remote, 5, 0, 1, 0.05, 0, &reply);
  P("nobody answers: %d\n", (int)st);
  /* The mode of the wait contains the local port: it answers from the same thread. */
  st = CFMessagePortSendRequest(remote, 6, 0, 1, 5, kCFRunLoopDefaultMode, &reply);
  P("same thread: %d reply %d\n", (int)st, reply != 0);
  if (reply)
    CFRelease(reply);
  CFMessagePortInvalidate(local);
  P("local valid %d source valid %d\n", CFMessagePortIsValid(local), CFRunLoopSourceIsValid(src));
  CFRelease(src);
  CFRelease(local);
  st = CFMessagePortSendRequest(remote, 7, 0, 1, 0, 0, 0);
  P("dead port: %d\n", (int)st);
  P("remote valid %d\n", CFMessagePortIsValid(remote));
  CFRelease(remote);

  /* Without a name. */
  local = CFMessagePortCreateLocal(0, 0, message_cb, &ctx, 0);
  P("no name: %d name %d\n", local != 0, local && CFMessagePortGetName(local) != 0);
  if (local) {
    P("set name: %d\n", CFMessagePortSetName(local, name));
    remote = CFMessagePortCreateRemote(0, name);
    P("remote of the new name: %d\n", remote != 0);
    dispatch_queue_t q = dispatch_queue_create("server", 0);
    CFMessagePortSetDispatchQueue(local, q);
    reply = 0;
    st = CFMessagePortSendRequest(remote, 8, 0, 20, 20, kCFRunLoopDefaultMode, &reply);
    P("dispatch queue: %d reply %d\n", (int)st, reply != 0);
    CFMessagePortSetDispatchQueue(local, 0);
    CFMessagePortInvalidate(local);
    CFRelease(local);
    if (remote)
      CFRelease(remote);
    if (reply)
      CFRelease(reply);
    dispatch_sync(q, ^{
    });
    dispatch_release(q);
  }
  CFRelease(name);
}

static void timer_cb(CFRunLoopTimerRef t, void* info) {
  (void)t;
  ++*(int*)info;
}

static void main_queue(void) {
  __block int n = 0;
  dispatch_async(dispatch_get_main_queue(), ^{
    n++;
    dispatch_async(dispatch_get_main_queue(), ^{
      n += 10;
    });
  });
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 30 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
    n += pthread_main_np() ? 100 : 1000;
    CFRunLoopStop(CFRunLoopGetCurrent());
  });
  SInt32 r = run(20);
  P("main queue: run %d blocks %d\n", (int)r, n);

  /* A block in the queue wakes a sleeping run loop. */
  dispatch_async(dispatch_get_global_queue(0, 0), ^{
    usleep(20000);
    dispatch_sync(dispatch_get_main_queue(), ^{
      n = 7;
    });
    dispatch_async(dispatch_get_main_queue(), ^{
      CFRunLoopStop(CFRunLoopGetMain());
    });
  });
  CFMachPortRef keep = CFMachPortCreate(0, port_cb, 0, 0);
  CFRunLoopSourceRef src = CFMachPortCreateRunLoopSource(0, keep, 0);
  CFRunLoopAddSource(CFRunLoopGetCurrent(), src, kCFRunLoopDefaultMode);
  r = run(20);
  P("dispatch_sync to the main queue: run %d value %d\n", (int)r, n);

  /* A run loop that waits for a port and a timer uses no CPU time. */
  int fired = 0;
  CFRunLoopTimerContext tc = {0, &fired, 0, 0, 0};
  CFRunLoopTimerRef timer = CFRunLoopTimerCreate(0, CFAbsoluteTimeGetCurrent() + 0.1, 0.1, 0, 0, timer_cb, &tc);
  CFRunLoopAddTimer(CFRunLoopGetCurrent(), timer, kCFRunLoopDefaultMode);
  struct rusage a, b;
  getrusage(RUSAGE_SELF, &a);
  r = run(1.05);
  getrusage(RUSAGE_SELF, &b);
  long us = (b.ru_utime.tv_sec - a.ru_utime.tv_sec + b.ru_stime.tv_sec - a.ru_stime.tv_sec) * 1000000L +
            b.ru_utime.tv_usec - a.ru_utime.tv_usec + b.ru_stime.tv_usec - a.ru_stime.tv_usec;
  P("timer: run %d fired %d\n", (int)r, fired >= 8 && fired <= 11);
  /* GREEN: green threads take turns, so a thread that waits for a socket wakes up often. */
  long switches = b.ru_nvcsw - a.ru_nvcsw;
  P("idle: %d\n", us < 200000 && (switches < 200 || getenv("GREEN")));
  if (us >= 200000 || (switches >= 200 && !getenv("GREEN")))
    fprintf(stderr, "1.05 s in the run loop used %ld us of CPU time and slept %ld times\n", us, switches);
  CFRunLoopTimerInvalidate(timer);
  CFRelease(timer);
  CFMachPortInvalidate(keep);
  CFRelease(src);
  CFRelease(keep);
}

/* A server in the parent, a client in a child that has not used CoreFoundation before. */
static void two_processes(void) {
  int gate[2];
  char c;
  if (pipe(gate))
    exit(1);
  fflush(stdout);
  pid_t pid = fork();
  if (!pid) {
    close(gate[1]);
    if (read(gate[0], &c, 1) != 1)
      _exit(1);
    snprintf(port_name, sizeof port_name, "at.test.cf-ports2.%d", (int)getppid());
    CFStringRef name = make_name();
    CFMessagePortRef r = CFMessagePortCreateRemote(0, name);
    if (!r)
      _exit(2);
    CFDataRef d = CFDataCreate(0, (const UInt8*)"child", 5), reply = 0;
    if (CFMessagePortSendRequest(r, 9, d, 20, 20, kCFRunLoopDefaultMode, &reply))
      _exit(3);
    int n = reply ? (int)CFDataGetLength(reply) : 0;
    if (CFMessagePortSendRequest(r, 4, d, 20, 20, 0, 0))
      _exit(4);
    _exit(40 + n);
  }
  snprintf(port_name, sizeof port_name, "at.test.cf-ports2.%d", (int)getpid());
  CFStringRef name = make_name();
  CFMessagePortContext ctx = {0, "parent", 0, 0, 0};
  CFMessagePortRef local = CFMessagePortCreateLocal(0, name, message_cb, &ctx, 0);
  CFRunLoopSourceRef src = CFMessagePortCreateRunLoopSource(0, local, 0);
  CFRunLoopAddSource(CFRunLoopGetCurrent(), src, kCFRunLoopDefaultMode);
  if (write(gate[1], "x", 1) != 1)
    exit(1);
  SInt32 r = run(20);
  int st = 0;
  waitpid(pid, &st, 0);
  P("child: exit %d signal %d, server run %d\n", WEXITSTATUS(st), WTERMSIG(st), (int)r);
  CFMessagePortInvalidate(local);
  CFRelease(src);
  CFRelease(local);
  CFRelease(name);
}

int main(void) {
  const char* env = getenv("TURNS");
  setvbuf(stdout, 0, _IOLBF, 0);
  int turns = env ? atoi(env) : 1;
  two_processes();
  for (int i = 0; i < turns; i++) {
    sum = calls = invalid = 0;
    mach_ports();
    message_ports();
    main_queue();
  }
  P("done\n");
  return 0;
}
