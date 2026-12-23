/* A thread number does not carry over what its last thread kept by number: thread-local variables, the functions
   of _tlv_atexit, the message of dlerror and the current queue of libdispatch. In a child of fork, a new thread
   takes the number of a thread of the parent that was still running. */
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern void _tlv_atexit(void (*)(void*), void*);

static __thread int x = 7;
static volatile int inside, release, dtors;
static const char* label; /* the current queue of a new thread that no thread number was used before */

static void destructor(void* who) {
  __atomic_add_fetch(&dtors, (int)(long)who, __ATOMIC_SEQ_CST);
}

static void use(void) {
  x = 42;
  _tlv_atexit(destructor, (void*)100L);
  dlopen("/nonexistent", RTLD_NOW);
}

static void running(void* a) {
  (void)a;
  use();
  inside = 1;
  while (!release)
    usleep(1000);
}

static void* on_queue(void* q) {
  dispatch_sync_f(q, 0, running);
  return 0;
}

static void* ends(void* a) {
  use();
  return a;
}

static void* check(void* who) {
  const char* e = dlerror();
  const char* l = dispatch_queue_get_label(DISPATCH_CURRENT_QUEUE_LABEL);
  int bad = 0;

  if (x != 7)
    bad = printf("%s: x is %d\n", (char*)who, x);
  if (e)
    bad = printf("%s: dlerror: %s\n", (char*)who, e);
  if (label && strcmp(l, label))
    bad = printf("%s: current queue '%s'\n", (char*)who, l);
  if (!label)
    label = l;
  _tlv_atexit(destructor, (void*)1L);
  return (void*)(long)bad;
}

static int run(void* (*f)(void*), void* a) {
  pthread_t t;
  void* r;

  if (pthread_create(&t, 0, f, a) || pthread_join(t, &r))
    return 1;
  return r != 0;
}

int main(void) {
  dispatch_queue_t q = dispatch_queue_create("q", 0);
  pthread_t t;
  int failed, st = 0;

  failed = run(check, "first thread");
  failed |= run(ends, 0);
  failed |= run(check, "after a thread that ended");

  if (pthread_create(&t, 0, on_queue, q))
    return 2;
  while (!inside)
    usleep(1000);

  dtors = 0;
  fflush(stdout);
  pid_t p = fork();
  if (!p) {
    int bad = run(check, "child of fork");
    /* Only the functions that the new thread registered. */
    if (dtors != 1)
      bad = printf("child of fork: destructors %d\n", dtors);
    fflush(stdout);
    _exit(bad != 0);
  }
  if (p < 0 || waitpid(p, &st, 0) != p || st)
    failed = 1;

  release = 1;
  pthread_join(t, 0);
  return failed;
}
