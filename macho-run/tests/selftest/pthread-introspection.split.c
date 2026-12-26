//--- pthread-introspection.c
// pthread_introspection_hook_install: the events of a joined and of a detached thread, which thread they are
// delivered on, and the chain of hooks. The expected output, pthread-introspection.expected, is from macOS 26 (x86_64),
// that of the worker of libdispatch from macOS 27.3: create comes on the worker itself, by which ThreadSanitizer
// recognizes it.
#include <dispatch/dispatch.h>
#include <pthread/introspection.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define MAXEV 64
static struct {
  unsigned event;
  pthread_t thread, self;
  int has_addr;
} ev[MAXEV];
static int nev, chained;
static pthread_introspection_hook_t prev;

static void hook(unsigned int event, pthread_t thread, void* addr, size_t size) {
  int i = __atomic_fetch_add(&nev, 1, __ATOMIC_SEQ_CST);

  if (i < MAXEV) {
    ev[i].event = event;
    ev[i].thread = thread;
    ev[i].self = pthread_self();
    ev[i].has_addr = addr && size;
  }
  if (prev)
    prev(event, thread, addr, size);
}

static void first(unsigned int event, pthread_t thread, void* addr, size_t size) {
  (void)event;
  (void)thread;
  (void)addr;
  (void)size;
  __atomic_fetch_add(&chained, 1, __ATOMIC_SEQ_CST);
}

static void* body(void* arg) {
  return arg;
}

/* The events of thread t from event number from on (the struct of a thread that has ended is reused). */
static void show(const char* what, int from, pthread_t t, pthread_t parent) {
  static const char* names[] = {"?", "create", "start", "terminate", "destroy"};

  printf("%s:", what);
  for (int i = from; i < nev && i < MAXEV; i++)
    if (ev[i].thread == t)
      printf(" %s(on %s%s)", ev[i].event <= 4 ? names[ev[i].event] : "?",
             ev[i].self == t ? "thread" : ev[i].self == parent ? "parent" : "other", ev[i].has_addr ? ", addr" : "");
  printf("\n");
}

static pthread_t worker;

static void work(void* arg) {
  worker = pthread_self();
  dispatch_semaphore_signal((dispatch_semaphore_t)arg);
}

int main(void) {
  pthread_t main_thread = pthread_self(), a, b;
  void* r;

  printf("first install returns NULL %d\n", pthread_introspection_hook_install(first) == NULL);
  prev = pthread_introspection_hook_install(hook);
  printf("second install returns the first %d\n", prev == first);

  pthread_create(&a, NULL, body, (void*)1);
  pthread_join(a, &r);
  show("joined", 0, a, main_thread);

  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
  int before = nev;
  pthread_create(&b, &at, body, NULL);
  for (int i = 0; i < 2000 && nev < before + 4; i++)
    usleep(1000);
  show("detached", before, b, main_thread);

  dispatch_semaphore_t done = dispatch_semaphore_create(0);
  before = nev;
  dispatch_async_f(dispatch_get_global_queue(0, 0), done, work);
  dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
  show("worker", before, worker, main_thread);
  printf("chained %d\n", chained == nev);
  return 0;
}
//--- pthread-introspection.expected
first install returns NULL 1
second install returns the first 1
joined: create(on parent, addr) start(on thread, addr) terminate(on thread, addr) destroy(on parent, addr)
detached: create(on parent, addr) start(on thread, addr) terminate(on thread, addr) destroy(on thread, addr)
worker: create(on thread, addr) start(on thread, addr)
chained 1
