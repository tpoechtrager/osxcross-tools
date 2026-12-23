// fork while another thread is in the runtime: the child must not wait for a lock that this thread held. The
// other thread sends messages and uses the locks of the reference counts, @synchronized, weak references,
// associated objects and atomic properties; each child does the same once, on objects of its own.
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

// The child of fork must end within 3 s. An alarm would not reach a child that waits for a mutex.
static int ends(pid_t p) {
  int st = 0;
  for (int i = 0; i < 3000; i++) {
    if (waitpid(p, &st, WNOHANG) == p)
      return !st;
    usleep(1000);
  }
  kill(p, SIGKILL);
  waitpid(p, &st, 0);
  return 0;
}

int main(void) {
  pthread_t t;
  A* a = [A new];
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
      if (p < 0 || !ends(p))
        break;
    }
    printf("lock %d: %d forks\n", which, i);
  }

  stop = 1;
  pthread_join(t, 0);
  return 0;
}
