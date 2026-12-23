/* Code of a thread on a stack that the program allocated belongs to this thread: a signal handler with SA_ONSTACK, and
   contexts of makecontext, also one that another thread continues. The exit code is the number of the first check that
   fails. */
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <ucontext.h>
#include <unistd.h>
#include "watchos-processes.h"
#if TARGET_OS_WATCH /* the headers mark it as unavailable, the C library has it */
int test_sigaltstack(const stack_t*, stack_t*) __asm__("_sigaltstack");
#define sigaltstack test_sigaltstack
#endif
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

static int n;
#define CHECK(c)                                                                                                       \
  do {                                                                                                                 \
    n++;                                                                                                               \
    if (!(c)) {                                                                                                        \
      fprintf(stderr, "check %d: %s (line %d)\n", n, #c, __LINE__);                                                    \
      return n;                                                                                                        \
    }                                                                                                                  \
  } while (0)

enum { THREADS = 4, STACK = 65536 };

static pthread_key_t key, pairKey;
static pthread_mutex_t recursive;
static int rounds = 2000;

/* The state of the calling thread is that of thread ID, which pthread_create gave the number SELF. */
static int isThread(pthread_t self, long id) {
  return pthread_equal(pthread_self(), self) && pthread_getspecific(key) == (void*)id && errno == (int)id;
}

/* ---- a handler on the alternate stack ---- */
static pthread_t signaled;
static volatile int handled, ownState, locked, childState;

static void handler(int sig) {
  char here;
  stack_t st;
  int status = 0;

  (void)sig;
  sigaltstack(NULL, &st);
  ownState = isThread(signaled, 2) && &here >= (char*)st.ss_sp && &here < (char*)st.ss_sp + st.ss_size;
  locked = pthread_mutex_trylock(&recursive);

  pid_t pid = fork();

  if (pid == 0)
    _exit(pthread_equal(pthread_self(), signaled) ? 7 : 1);
  childState = waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 7;
  errno = 2;
  handled = 1;
}

static void* onAltStack(void* arg) {
  struct sigaction sa = {0};
  stack_t st = {0};

  (void)arg;
  signaled = pthread_self();
  pthread_setspecific(key, (void*)2);
  st.ss_size = STACK;
  st.ss_sp = malloc(STACK);
  sigaltstack(&st, NULL);
  sa.sa_handler = handler;
  sa.sa_flags = SA_ONSTACK;
  sigaction(SIGUSR1, &sa, NULL);
  errno = 2;
  pthread_kill(pthread_self(), SIGUSR1);
  return (void*)(long)(handled && isThread(signaled, 2));
}

/* ---- contexts: every thread switches between two of its own ---- */
struct pair {
  ucontext_t outer, inner;
  long id;
  int wrong;
};

static void inner(void) {
  struct pair* p = pthread_getspecific(pairKey);

  for (;;) {
    if (pthread_getspecific(pairKey) != p || !isThread(pthread_self(), p->id))
      p->wrong++;
    pthread_setspecific(key, (void*)(p->id + 100));
    errno = (int)p->id + 100;
    swapcontext(&p->inner, &p->outer);
  }
}

static void prepare(ucontext_t* uc, void (*f)(void)) {
  getcontext(uc);
  uc->uc_stack.ss_sp = malloc(STACK);
  uc->uc_stack.ss_size = STACK;
  uc->uc_link = NULL;
  makecontext(uc, f, 0);
}

static void* switches(void* arg) {
  struct pair* p = calloc(1, sizeof *p);
  pthread_t self = pthread_self();

  pthread_setspecific(pairKey, p);
  p->id = (long)arg;
  prepare(&p->inner, inner);

  for (int i = 0; i < rounds; i++) {
    pthread_setspecific(key, arg);
    errno = (int)p->id;
    swapcontext(&p->outer, &p->inner);
    if (!isThread(self, p->id + 100))
      p->wrong++;
  }

  return (void*)(long)(p->wrong == 0);
}

/* ---- a context that starts in one thread and goes on in another ---- */
static ucontext_t moving, back;
static pthread_t seen[2];

static void moves(void) {
  seen[0] = pthread_self();
  swapcontext(&moving, &back);
  seen[1] = pthread_self();
  swapcontext(&moving, &back);
}

static void* goesOn(void* arg) {
  (void)arg;
  swapcontext(&back, &moving);
  return (void*)(long)pthread_equal(seen[1], pthread_self());
}

int main(void) {
  pthread_mutexattr_t a;
  pthread_t t[THREADS];
  void* r;

  if (getenv("TURNS"))
    rounds = 50;
  CHECK(pthread_key_create(&key, NULL) == 0 && pthread_key_create(&pairKey, NULL) == 0);
  pthread_mutexattr_init(&a);
  pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
  CHECK(pthread_mutex_init(&recursive, &a) == 0 && pthread_mutex_lock(&recursive) == 0);

  pthread_setspecific(key, (void*)1);
  errno = 1;
  CHECK(pthread_create(&t[0], NULL, onAltStack, NULL) == 0 && pthread_join(t[0], &r) == 0);
  CHECK(r);
  CHECK(ownState);
  CHECK(locked == EBUSY);
  CHECK(childState);
  CHECK(isThread(pthread_self(), 1));

  for (long i = 0; i < THREADS; i++)
    CHECK(pthread_create(&t[i], NULL, switches, (void*)(i + 10)) == 0);
  CHECK(switches((void*)1));

  for (int i = 0; i < THREADS; i++) {
    CHECK(pthread_join(t[i], &r) == 0);
    CHECK(r);
  }

  prepare(&moving, moves);
  swapcontext(&back, &moving);
  CHECK(pthread_equal(seen[0], pthread_self()));
  CHECK(pthread_create(&t[0], NULL, goesOn, NULL) == 0 && pthread_join(t[0], &r) == 0);
  CHECK(r);
  return 0;
}
