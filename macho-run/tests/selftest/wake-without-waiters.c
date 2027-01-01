// The C library makes no wake call for an address that nobody waits on, and loses no wakeup by that: handovers in which
// the other thread is just about to wait, after timeouts, cancellation and fork, and between processes. With
// EXPECT=direct (native x86_64 with real threads) the test counts the wake calls.
#include <errno.h>
#include <mach/mach.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define CHECK(cond)                                                              \
  do {                                                                           \
    if (!(cond)) {                                                               \
      fprintf(stderr, "wake-without-waiters: line %d: %s\n", __LINE__, #cond);   \
      _exit(1);                                                                  \
    }                                                                            \
  } while (0)
#define LOAD(p) __atomic_load_n(p, __ATOMIC_ACQUIRE)
#define STORE(p, v) __atomic_store_n(p, v, __ATOMIC_RELEASE)

extern int __ulock_wait(uint32_t operation, void* addr, uint64_t value, uint32_t microseconds);
extern int __ulock_wake(uint32_t operation, void* addr, uint64_t value);

static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t c = PTHREAD_COND_INITIALIZER;
static pthread_rwlock_t rw = PTHREAD_RWLOCK_INITIALIZER;
static pthread_once_t once;
static semaphore_t sem;
static uint32_t word;
static int flag;

// Round I: the other thread starts to wait (taker) at about the moment at which the main thread ends the wait (giver).
static int go, done;
static volatile int sink;

static void pause_for(int n) {
  for (int i = 0; i < n; i++)
    sink = i;
}

// The other thread must come here; if it does not, a wakeup was lost.
static void wait_until(int* p, int v) {
  const time_t end = time(NULL) + 30;

  for (int i = 0; LOAD(p) != v; i++) {
    if (i > 2000) {
      sched_yield();
      CHECK(time(NULL) < end); // lost wakeup
    }
  }
}

enum { COND, COND_ALL, READ, WRITE, WRITE_AFTER_READER, MUTEX, ULOCK, ONCE, SEMAPHORE, KINDS };

static int delay, round_now;
static void once_slow(void) {
  STORE(&go, round_now);
  pause_for(delay);
}

static void begin(int kind, int i) {
  static const pthread_once_t fresh = PTHREAD_ONCE_INIT;

  switch (kind) {
    case READ:
    case WRITE:
      CHECK(pthread_rwlock_wrlock(&rw) == 0);
      break;
    case WRITE_AFTER_READER:
      CHECK(pthread_rwlock_rdlock(&rw) == 0);
      break;
    case MUTEX:
      CHECK(pthread_mutex_lock(&m) == 0);
      break;
    case ONCE:
      once = fresh;
      round_now = i;
      return; // GO comes from the initializer
  }
  STORE(&go, i);
}

static void give(int kind, int i) {
  switch (kind) {
    case COND:
    case COND_ALL:
      pthread_mutex_lock(&m);
      flag = i;
      pthread_mutex_unlock(&m);
      CHECK((kind == COND ? pthread_cond_signal(&c) : pthread_cond_broadcast(&c)) == 0);
      break;
    case READ:
    case WRITE:
    case WRITE_AFTER_READER:
      CHECK(pthread_rwlock_unlock(&rw) == 0);
      break;
    case MUTEX:
      CHECK(pthread_mutex_unlock(&m) == 0);
      break;
    case ULOCK:
      STORE(&word, (uint32_t)i);
      __ulock_wake(1, &word, 0);
      break;
    case ONCE:
      CHECK(pthread_once(&once, once_slow) == 0);
      break;
    case SEMAPHORE:
      CHECK(semaphore_signal(sem) == KERN_SUCCESS);
      break;
  }
}

static void take(int kind, int i) {
  switch (kind) {
    case COND:
    case COND_ALL:
      pthread_mutex_lock(&m);
      while (flag != i)
        pthread_cond_wait(&c, &m);
      pthread_mutex_unlock(&m);
      break;
    case READ:
      CHECK(pthread_rwlock_rdlock(&rw) == 0 && pthread_rwlock_unlock(&rw) == 0);
      break;
    case WRITE:
    case WRITE_AFTER_READER:
      CHECK(pthread_rwlock_wrlock(&rw) == 0 && pthread_rwlock_unlock(&rw) == 0);
      break;
    case MUTEX:
      CHECK(pthread_mutex_lock(&m) == 0 && pthread_mutex_unlock(&m) == 0);
      break;
    case ULOCK:
      while (LOAD(&word) != (uint32_t)i)
        __ulock_wait(1, &word, (uint32_t)i - 1, 0);
      break;
    case ONCE:
      CHECK(pthread_once(&once, once_slow) == 0);
      break;
    case SEMAPHORE:
      CHECK(semaphore_wait(sem) == KERN_SUCCESS);
      break;
  }
}

static int kind_now;
static void* taker(void* a) {
  for (int i = 1;; i++) {
    while (LOAD(&go) != i)
      if (LOAD(&go) < 0)
        return a;
      else
        sched_yield();
    take(kind_now, i);
    STORE(&done, i);
  }
}

static double now(void) {
  struct timespec t;

  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void handovers(void) {
  CHECK(semaphore_create(mach_task_self(), &sem, SYNC_POLICY_FIFO, 0) == KERN_SUCCESS);
  for (int kind = 0; kind < KINDS; kind++) {
    pthread_t t;
    const double end = now() + 0.4;

    go = done = flag = 0;
    word = 0;
    kind_now = kind;
    CHECK(pthread_create(&t, NULL, taker, NULL) == 0);
    for (int i = 1; i <= 20000 && now() < end; i++) {
      delay = i * 379 % 60000; // up to 15 us: before, during and after the way into the wait
      begin(kind, i);
      if (kind != ONCE)
        pause_for(delay);
      give(kind, i);
      wait_until(&done, i);
    }
    STORE(&go, -1);
    CHECK(pthread_join(t, NULL) == 0);
  }
}

// Threads that wait somewhere else all the time.
static pthread_mutex_t idle_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t idle_c = PTHREAD_COND_INITIALIZER;
static int idle_end;
static void* idle(void* a) {
  pthread_mutex_lock(&idle_m);
  while (!idle_end)
    pthread_cond_wait(&idle_c, &idle_m);
  pthread_mutex_unlock(&idle_m);
  return a;
}

#define OBJECTS 64
static struct object {
  pthread_mutex_t m;
  pthread_cond_t c;
  pthread_rwlock_t rw;
  uint32_t word;
} objects[OBJECTS];

#ifdef __x86_64__
extern long (*mrun_direct_wake)(volatile void* addr, long n);
static long (*real_wake)(volatile void*, long);
#endif
static int calls;
static long count_wake(volatile void* addr, long n) {
  __atomic_add_fetch(&calls, 1, __ATOMIC_SEQ_CST);
#ifdef __x86_64__
  return real_wake(addr, n);
#else
  (void)addr;
  return n;
#endif
}

static void* canceled(void* a) {
  struct object* o = a;

  pthread_mutex_lock(&o->m);
  pthread_cleanup_push((void (*)(void*))pthread_mutex_unlock, &o->m);
  for (;;)
    pthread_cond_wait(&o->c, &o->m);
  pthread_cleanup_pop(0);
}

// Uses every object without a waiter. LIMIT: some of them can have the hash of an address on which the idle thread waits.
static void quiet(int line) {
  calls = 0;
  for (int i = 0; i < OBJECTS; i++) {
    struct object* o = &objects[i];

    pthread_cond_signal(&o->c);
    pthread_cond_broadcast(&o->c);
    pthread_rwlock_wrlock(&o->rw);
    pthread_rwlock_unlock(&o->rw);
    pthread_rwlock_rdlock(&o->rw);
    pthread_rwlock_unlock(&o->rw);
    CHECK(__ulock_wake(1, &o->word, 0) == -1 && errno == ENOENT);
  }
  if (calls > OBJECTS * 5 / 8) {
    fprintf(stderr, "wake-without-waiters: line %d: %d of %d wake calls for nobody\n", line, calls, OBJECTS * 5);
    _exit(1);
  }
}

static void count(void) {
  for (int i = 0; i < OBJECTS; i++) {
    struct object* o = &objects[i];

    CHECK(pthread_mutex_init(&o->m, NULL) == 0 && pthread_cond_init(&o->c, NULL) == 0 && pthread_rwlock_init(&o->rw, NULL) == 0);
  }
  quiet(__LINE__);

  // The waits of these have ended by a timeout or a cancel.
  for (int i = 0; i < OBJECTS; i++) {
    struct object* o = &objects[i];
    const struct timespec t = {0, 100000};
    pthread_t p;
    void* r;

    pthread_mutex_lock(&o->m);
    int e = pthread_cond_timedwait_relative_np(&o->c, &o->m, &t);
    CHECK(e == ETIMEDOUT || e == 0);
    pthread_mutex_unlock(&o->m);
    __ulock_wait(1, &o->word, 0, 100);
    CHECK(pthread_create(&p, NULL, canceled, o) == 0);
    if (i % 2)
      usleep(500);
    CHECK(pthread_cancel(p) == 0 && pthread_join(p, &r) == 0 && r == PTHREAD_CANCELED);
  }
  quiet(__LINE__);
}

// The waiters are in another process, so this one does not know them.
static void shared_objects(void) {
  struct shared {
    pthread_mutex_t m;
    pthread_cond_t c;
    pthread_rwlock_t rw;
    uint32_t word;
    int flag, ready;
  }* s = mmap(NULL, sizeof *s, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
  pthread_mutexattr_t ma;
  pthread_condattr_t ca;
  pthread_rwlockattr_t ra;
  int st;

  CHECK(s != MAP_FAILED);
  CHECK(pthread_mutexattr_init(&ma) == 0 && pthread_mutexattr_setpshared(&ma, PTHREAD_PROCESS_SHARED) == 0);
  CHECK(pthread_condattr_init(&ca) == 0 && pthread_condattr_setpshared(&ca, PTHREAD_PROCESS_SHARED) == 0);
  CHECK(pthread_rwlockattr_init(&ra) == 0 && pthread_rwlockattr_setpshared(&ra, PTHREAD_PROCESS_SHARED) == 0);
  CHECK(pthread_mutex_init(&s->m, &ma) == 0 && pthread_cond_init(&s->c, &ca) == 0 && pthread_rwlock_init(&s->rw, &ra) == 0);
  CHECK(pthread_rwlock_wrlock(&s->rw) == 0);

  pid_t pid = fork();
  if (pid == 0) {
    alarm(30);
    pthread_mutex_lock(&s->m);
    STORE(&s->ready, 1);
    while (!s->flag)
      pthread_cond_wait(&s->c, &s->m);
    pthread_mutex_unlock(&s->m);
    STORE(&s->ready, 2);
    CHECK(pthread_rwlock_rdlock(&s->rw) == 0);
    STORE(&s->ready, 3);
    while (!LOAD(&s->word))
      __ulock_wait(3, &s->word, 0, 0); // UL_COMPARE_AND_WAIT_SHARED
    _exit(6);
  }

  wait_until(&s->ready, 1);
  usleep(20000);
  pthread_mutex_lock(&s->m);
  s->flag = 1;
  pthread_mutex_unlock(&s->m);
  pthread_cond_signal(&s->c);
  wait_until(&s->ready, 2);
  usleep(20000);
  CHECK(pthread_rwlock_unlock(&s->rw) == 0);
  wait_until(&s->ready, 3);
  usleep(20000);
  STORE(&s->word, 1);
  __ulock_wake(3, &s->word, 0);
  CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 6);
}

// A signal handler calls fork, once, while the thread waits. The wait ends in the child too, which has no other waiter.
// macOS 27.3 (arm64) kills such a child with SIGTRAP when it returns from the handler: the test table asks for this
// part with FORK_IN_WAIT.
static volatile sig_atomic_t forked;
static volatile pid_t child;
static void fork_now(int sig) {
  signal(sig, SIG_DFL);
  child = fork();
  forked = 1;
}

static pthread_cond_t c2 = PTHREAD_COND_INITIALIZER;
static int waiting, flag2;
static void* waiter(void* a) {
  pthread_mutex_lock(&m);
  STORE(&waiting, 1);
  while (!flag2)
    pthread_cond_wait(&c2, &m);
  pthread_mutex_unlock(&m);
  return a;
}

static void fork_in_wait(void) {
  int st;

  signal(SIGALRM, fork_now);
  pthread_mutex_lock(&m);
  ualarm(20000, 0);
  while (!forked)
    pthread_cond_wait(&c2, &m);
  pthread_mutex_unlock(&m);

  if (child == 0) {
    pthread_t t;

    alarm(30);
    // On the address of the interrupted wait: a wrong count for that address does harm here.
    CHECK(pthread_create(&t, NULL, waiter, NULL) == 0);
    wait_until(&waiting, 1);
    usleep(50000);
    pthread_mutex_lock(&m);
    flag2 = 1;
    pthread_mutex_unlock(&m);
    pthread_cond_signal(&c2);
    CHECK(pthread_join(t, NULL) == 0);
    quiet(__LINE__);
    _exit(5);
  }
  CHECK(child > 0 && waitpid(child, &st, 0) == child && WIFEXITED(st) && WEXITSTATUS(st) == 5);
}

int main(void) {
  const char* expect = getenv("EXPECT");
  sigset_t set, before;
  pthread_t t;

  if (expect && !strcmp(expect, "direct")) {
#ifdef __x86_64__
    CHECK(mrun_direct_wake);
    real_wake = mrun_direct_wake;
    mrun_direct_wake = count_wake;
#endif
  }
  (void)count_wake;
  // The thread inherits the mask: SIGALRM of fork_in_wait has to reach this one.
  sigemptyset(&set);
  sigaddset(&set, SIGALRM);
  CHECK(pthread_sigmask(SIG_BLOCK, &set, &before) == 0);
  CHECK(pthread_create(&t, NULL, idle, NULL) == 0);
  CHECK(pthread_sigmask(SIG_SETMASK, &before, NULL) == 0);
  handovers();
  count();
  shared_objects();
  if (getenv("FORK_IN_WAIT"))
    fork_in_wait();
  pthread_mutex_lock(&idle_m);
  idle_end = 1;
  pthread_mutex_unlock(&idle_m);
  pthread_cond_signal(&idle_c);
  CHECK(pthread_join(t, NULL) == 0);
  puts("wake-without-waiters: ok");
  return 0;
}
