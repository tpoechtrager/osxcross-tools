//--- objc-fork.m
// fork while another thread is in the runtime: the child must not wait for a lock that this thread held. The
// other thread sends messages and uses the locks of the reference counts, @synchronized, weak references,
// associated objects and atomic properties; each child does the same once, on objects of its own. Then fork while the
// other thread is inside @synchronized and inside +initialize: as on macOS 26, the child can lock the object, and it is
// ended by SIGABRT when it uses the class.
#import <objc/NSObject.h>
#import <objc/runtime.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

@interface A : NSObject
@property(atomic, retain) id value;
@end
@implementation A
@synthesize value;
@end

static volatile int inside, leave;

static void hold(void) {
  inside = 1;
  while (!leave)
    usleep(1000);
}

@interface Slow : NSObject
@end
@implementation Slow
+ (void)initialize {
  hold();
}
@end

static const char key;
static volatile int stop;

static void use(A* a, int which) {
  if (which == 0)
    [a self];
  if (which == 1)
    [[a retain] release];
  if (which == 2) {
    @synchronized(a) {
    }
  }
  if (which == 3) {
    id w = nil;
    objc_storeWeak(&w, a);
    objc_storeWeak(&w, nil);
  }
  if (which == 4) {
    objc_setAssociatedObject(a, &key, a, OBJC_ASSOCIATION_ASSIGN);
    objc_getAssociatedObject(a, &key);
  }
  if (which == 5) {
    @autoreleasepool {
      a.value = a;
      [a.value self];
      a.value = nil;
    }
  }
}

static volatile int which;

static void* work(void* p) {
  A* a = [A new];
  while (!stop)
    use(a, which);
  return p;
}

static A* shared;

static void* in_synchronized(void* p) {
  @synchronized(shared) {
    hold();
  }
  return p;
}

static void* in_initialize(void* p) {
  [Slow self];
  return p;
}

// The child of fork must end within 3 s, by the signal SIG or with the status 0. An alarm would not reach a child that
// waits for a mutex.
static int ends(pid_t p, int sig) {
  int st = 0;
  for (int i = 0; i < 3000; i++) {
    if (waitpid(p, &st, WNOHANG) == p) {
      if (sig ? WIFSIGNALED(st) && WTERMSIG(st) == sig : !st)
        return 1;
      fprintf(stderr, "child: status %#x after %d ms\n", st, i);
      return 0;
    }
    usleep(1000);
  }
  fprintf(stderr, "child: still runs after 3 s\n");
  kill(p, SIGKILL);
  waitpid(p, &st, 0);
  return 0;
}

int main(void) {
  pthread_t t;
  A* a = [A new];
  setvbuf(stdout, 0, _IONBF, 0); // abort in the child would write the buffer again
  if (pthread_create(&t, 0, work, 0))
    return 1;

  for (which = 0; which < 6; which++) {
    int i;
    usleep(1000);
    for (i = 0; i < 40; i++) {
      pid_t p = fork();
      if (!p) {
        use([A new], which);
        _exit(0);
      }
      if (p < 0 || !ends(p, 0))
        break;
    }
    printf("lock %d: %d forks\n", which, i);
  }

  stop = 1;
  pthread_join(t, 0);

  shared = a;
  for (int i = 0; i < 2; i++) {
    inside = leave = 0;
    if (pthread_create(&t, 0, i ? in_initialize : in_synchronized, 0))
      return 1;
    while (!inside)
      usleep(1000);
    pid_t p = fork();
    if (!p) {
      if (i)
        [Slow self];
      else
        use(shared, 2);
      _exit(0);
    }
    printf("%s: %s\n", i ? "+initialize" : "@synchronized", p > 0 && ends(p, i ? SIGABRT : 0) ? "ok" : "wrong");
    leave = 1;
    pthread_join(t, 0);
  }

  return 0;
}
//--- objc-fork.expected
lock 0: 40 forks
lock 1: 40 forks
lock 2: 40 forks
lock 3: 40 forks
lock 4: 40 forks
lock 5: 40 forks
@synchronized: ok
+initialize: ok
