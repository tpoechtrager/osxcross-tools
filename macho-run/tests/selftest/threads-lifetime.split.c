/* Thread ids and keys, what runs when a thread or the program ends, and threads next to fork and zones. */
//--- thr-exit.c
/* How the program ends when a thread other than the main one does it. MODE (environment): "fault" reads address 0
   in a thread, "abort" and "exit" call abort and exit(3), "main" ends the main thread with pthread_exit while the
   other threads finish (exit status 0), "mainexit" ends the main thread and then exit(7) comes from the other. */
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static const char* mode = "";
static void* sleeper(void* arg)
{
  (void) arg;
  usleep(1000000); /* longer than the others */
  return 0;
}
static void* worker(void* arg)
{
  (void) arg;
  usleep(20000);
  if (!strcmp(mode, "fault"))
    return (void*) (long) *(volatile int*) 0;
  if (!strcmp(mode, "abort"))
    abort();
  if (!strcmp(mode, "exit"))
    exit(3);
  if (!strcmp(mode, "mainexit"))
    exit(7);
  return 0;
}
int main(void)
{
  pthread_t t, s;
  if (getenv("MODE"))
    mode = getenv("MODE");
  pthread_create(&s, 0, sleeper, 0);
  pthread_create(&t, 0, worker, 0);
  if (!strcmp(mode, "main") || !strcmp(mode, "mainexit"))
    pthread_exit(0);
  pthread_join(t, 0);
  pthread_join(s, 0);
  return 0;
}
//--- thr-key-dtor.c
/* Key destructors at thread exit, as in Apple's libpthread: before a key's destructor runs, the value
   of every key (also of one without a destructor) is NULL, and a destructor that sets its value again
   runs at most 4 times (PTHREAD_DESTRUCTOR_ITERATIONS). */
#include <pthread.h>
#include <stdio.h>
static pthread_key_t plain, with_dtor;
static int errors, calls;
static void dtor(void *v)
{
  /* "plain" was created before this key, so its turn in the round came first. */
  if (pthread_getspecific(plain) != 0) errors |= 1;
  calls++;
  pthread_setspecific(with_dtor, v);
}
static void *work(void *arg)
{
  pthread_setspecific(plain, arg);
  pthread_setspecific(with_dtor, arg);
  return 0;
}
int main(void)
{
  pthread_t t;
  pthread_key_create(&plain, 0);
  pthread_key_create(&with_dtor, dtor);
  pthread_create(&t, 0, work, (void *) 1);
  pthread_join(t, 0);
  if (calls != 4) errors |= 2;
  printf("errors %d calls %d\n", errors, calls);
  return errors;
}
//--- thr-key-order.c
/* The destructors of the keys of a program run while the locale that the thread has set with uselocale is still in use. The
   .expected file is the output on macOS 27. */
#include <locale.h>
#include <pthread.h>
#include <stdio.h>
#include <xlocale.h>

static pthread_key_t first, second;
static locale_t german;

static void destroy_first(void* v) {
  printf("first %ld, second %ld, %.1f\n", (long)v, (long)pthread_getspecific(second), 1.5);
}

static void destroy_second(void* v) {
  printf("second %ld, %.1f\n", (long)v, 1.5);
}

static void* thread(void* arg) {
  uselocale(german);
  pthread_setspecific(first, (void*)1);
  pthread_setspecific(second, (void*)2);
  printf("thread %.1f\n", 1.5);
  return arg;
}

int main(void) {
  pthread_t t;

  german = newlocale(LC_ALL_MASK, "de_DE.UTF-8", NULL);
  pthread_key_create(&first, destroy_first);
  pthread_key_create(&second, destroy_second);
  pthread_create(&t, NULL, thread, NULL);
  pthread_join(t, NULL);
  printf("main %.1f\n", 1.5);
  return 0;
}
//--- thr-key-order.expected
thread 1,5
first 1, second 2, 1,5
second 2, 1,5
main 1.5
//--- tlv-dtor-order.c
/* The functions of _tlv_atexit run at thread exit as the destructor of the first key, as in dyld, so before the
   destructor of a key that the program creates later. Such a destructor (emutls creates its key lazily) may free
   what a registered function still reads. */
#include <pthread.h>
#include <stdio.h>

extern void _tlv_atexit(void (*)(void*), void*);

static pthread_key_t key;
static int freed, errors, atexit_ran, key_dtor_ran;

static void tlv_fn(void* arg) {
  (void)arg;
  atexit_ran = 1;
  if (freed)
    errors |= 1;  /* the key's destructor ran first */
}

static void key_dtor(void* v) {
  (void)v;
  freed = 1;
  key_dtor_ran = 1;
}

static void* work(void* arg) {
  (void)arg;
  pthread_setspecific(key, (void*)1);
  _tlv_atexit(tlv_fn, 0);
  return 0;
}

int main(void) {
  pthread_t t;

  pthread_key_create(&key, key_dtor);
  pthread_create(&t, 0, work, 0);
  pthread_join(t, 0);
  if (!atexit_ran || !key_dtor_ran)
    errors |= 2;
  printf("errors %d\n", errors);
  return errors;
}
//--- thr-id-fork.c
/* The thread id of the only thread of a child differs from that of the parent's main thread, and both stay positive
   in an int: sanitizer reports print them as one. */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

/* The low 32 bits are a small number, not one made of the process id. */
static int fits(uint64_t id) {
  return (uint32_t)id > 0 && (uint32_t)id < 0x100000;
}

int main(void) {
  uint64_t parent = 0, child = 0;
  int p[2];
  if (pthread_threadid_np(NULL, &parent) || pipe(p))
    return 1;
  pid_t pid = fork();
  if (!pid) {
    pthread_threadid_np(NULL, &child);
    write(p[1], &child, sizeof child);
    _exit(0);
  }
  if (read(p[0], &child, sizeof child) != sizeof child)
    return 1;
  waitpid(pid, 0, 0);
  printf("parent set: %d\nchild set: %d\ndiffer: %d\n", parent != 0, child != 0, parent != child);
  printf("fit in an int: %d %d\n", fits(parent), fits(child));
  return 0;
}
//--- thr-id-fork.expected
parent set: 1
child set: 1
differ: 1
fit in an int: 1 1
//--- thr-atfork.c
/* Threads that call pthread_atfork at the same time: fork runs every handler. Each round is a child
   process with an empty list of its own. */
#include <pthread.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

#define N 4
#define EACH 8
static int ran;
static volatile int ready;

static void prepare(void) {
  ran++;
}

static void* work(void* a) {
  __atomic_add_fetch(&ready, 1, __ATOMIC_SEQ_CST);
  while (ready != N)
    ;
  for (int i = 0; i < EACH; i++)
    pthread_atfork(prepare, 0, 0);
  return a;
}

static int round_of_threads(void) {
  pthread_t t[N];

  for (int i = 0; i < N; i++)
    if (pthread_create(&t[i], 0, work, 0))
      return 2;
  for (int i = 0; i < N; i++)
    pthread_join(t[i], 0);

  pid_t p = fork();
  if (!p)
    _exit(0);
  waitpid(p, 0, 0);
  if (ran != N * EACH)
    printf("%d of %d handlers ran\n", ran, N * EACH);
  return ran != N * EACH;
}

int main(void) {
  for (int r = 0; r < 30; r++) {
    int st = 0;
    pid_t p = fork();

    if (!p) {
      int rc = round_of_threads();
      fflush(stdout);
      _exit(rc);
    }
    if (p < 0 || waitpid(p, &st, 0) != p || st)
      return 1;
  }
  return 0;
}
//--- thr-create-fail.c
/* A pthread_create that fails for lack of memory does not disturb the threads that others create and join: the
   thread number of the failed one may be taken at once. */
#include <pthread.h>
#include <stdio.h>

static volatile int stop;

static void* never(void* a) {
  return a;
}

static void* fail(void* a) {
  pthread_attr_t attr;
  pthread_t t;

  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, (size_t)1 << (sizeof(void*) == 8 ? 46 : 31));
  while (!stop)
    if (!pthread_create(&t, &attr, never, 0))
      return (void*)1;
  return a;
}

static void* work(void* a) {
  return a;
}

static void* create(void* a) {
  pthread_t t;
  void* r;

  for (long i = 1; i <= 1000 && !stop; i++) {
    if (pthread_create(&t, 0, work, (void*)i) || pthread_join(t, &r) || r != (void*)i) {
      printf("thread %ld: create or join went wrong\n", i);
      stop = 1;
      return (void*)1;
    }
  }
  return a;
}

int main(void) {
  pthread_t f[4], c[4];
  void* r;
  int bad = 0;

  for (int i = 0; i < 4; i++)
    if (pthread_create(&f[i], 0, fail, 0) || pthread_create(&c[i], 0, create, 0))
      return 1;
  for (int i = 0; i < 4; i++) {
    pthread_join(c[i], &r);
    bad |= r != 0;
  }
  stop = 1;
  for (int i = 0; i < 4; i++) {
    pthread_join(f[i], &r);
    bad |= r != 0;
  }
  return bad;
}
//--- thr-create-limit.c
/* When the host has no thread left, pthread_create returns EAGAIN, and the program goes on. On Linux, RLIMIT_NPROC also
   counts threads, but not for root. On macOS it does not. */
#include <errno.h>
#include <pthread.h>
#include <sys/resource.h>

static void* work(void* a) {
  return a;
}

int main(void) {
  struct rlimit old, one;
  pthread_t t;
  void* r;
  int e;

  if (getrlimit(RLIMIT_NPROC, &old))
    return 1;
  if (setrlimit(RLIMIT_NPROC, &old) || getrlimit(RLIMIT_NPROC, &old)) /* macOS lowers the hard limit */
    return 1;
  one = old;
  one.rlim_cur = 1;
  for (int i = 0; i < 20; i++) {
    if (setrlimit(RLIMIT_NPROC, &one))
      return 2;
    e = pthread_create(&t, 0, work, &e);
    if (setrlimit(RLIMIT_NPROC, &old))
      return 3;
    if (e && e != EAGAIN)
      return 4;
    if (!e && (pthread_join(t, &r) || r != &e))
      return 5;
    if (pthread_create(&t, 0, work, &e) || pthread_join(t, &r) || r != &e)
      return 6;
  }
  return 0;
}
//--- thr-sleep.c
/* Sleeping and timed waits. With green threads they run on a virtual clock, where a long sleep costs no time;
   with real threads the sleep takes its time, so the test is told (REAL=1) to sleep one second. */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t c = PTHREAD_COND_INITIALIZER;
static int order[3], n;
static void *sl(void *arg)
{
  long id = (long) arg;
  usleep(id == 1 ? 300000 : id == 2 ? 100000 : 200000);   /* 2 first, then 3, then 1 */
  pthread_mutex_lock(&m);
  order[n++] = (int) id;
  pthread_mutex_unlock(&m);
  return 0;
}
int main(void)
{
  pthread_t t[3];
  for (long i = 1; i <= 3; i++)
    pthread_create(&t[i - 1], 0, sl, (void *) i);
  for (int i = 0; i < 3; i++)
    pthread_join(t[i], 0);
  printf("order %d %d %d\n", order[0], order[1], order[2]);
  if (order[0] != 2 || order[1] != 3 || order[2] != 1) return 1;
  struct timespec ts = { 0, 50000000 };
  nanosleep(&ts, 0);
  sleep(getenv("REAL") ? 1 : 3600); /* 3600 returns at once on the virtual clock */
  struct timespec rel;
  struct timeval tv;
  gettimeofday(&tv, 0);
  rel.tv_sec = tv.tv_sec;
  rel.tv_nsec = tv.tv_usec * 1000 + 20000000;
  if (rel.tv_nsec >= 1000000000) { rel.tv_sec++; rel.tv_nsec -= 1000000000; }
  pthread_mutex_lock(&m);
  int r = pthread_cond_timedwait(&c, &m, &rel);   /* nobody signals */
  pthread_mutex_unlock(&m);
  printf("timedwait %d\n", r);
  return r == ETIMEDOUT ? 0 : 2;
}
//--- thr-zones.c
/* malloc_zone_from_ptr and malloc_size while another thread creates and destroys zones: the list of zones must
   not be read at an entry that just left it, nor a zone that was unmapped. */
#include <malloc/malloc.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

static volatile int stop;
static volatile long walks;

static void* ask(void* a) {
  while (!stop) {
    long local = 0;
    if (malloc_zone_from_ptr(&local) || malloc_size(&local))
      abort();
    walks++;
  }
  return a;
}

int main(void) {
  pthread_t t;
  if (pthread_create(&t, 0, ask, 0))
    return 1;
  while (!walks)
    ;
  for (int i = 0; i < 2000; i++) {
    malloc_zone_t* z[2];
    z[0] = malloc_create_zone(0, 0);
    z[1] = malloc_create_zone(0, 0);
    if (!z[0] || !z[1])
      return 2;
    malloc_destroy_zone(z[0]);
    malloc_destroy_zone(z[1]);
  }
  stop = 1;
  pthread_join(t, 0);
  return 0;
}
//--- timer-exit.c
/* The program ends while the interval timer fires and another thread runs: the timer thread of the loader must not
   signal the runner process that the end of the program kills. */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/time.h>
#include <unistd.h>

static volatile sig_atomic_t hits;

static void count(int sig) {
    (void)sig;
    hits++;
}

static void* spin(void* arg) {
    for (;;) {
        getpid();
    }

    return arg;
}

int main(void) {
    struct itimerval it = {{0, 100}, {0, 100}};
    pthread_t t;

    signal(SIGALRM, count);

    if (pthread_create(&t, NULL, spin, NULL) || setitimer(ITIMER_REAL, &it, NULL)) {
        printf("FAIL: no thread or timer\n");
        return 1;
    }

    while (hits < 20) {
        getpid();
    }

    printf("ok\n");
    return 0;
}
//--- thr-clone-fail.c
/* The native helper cannot start the thread: the script sets the helper's limit of processes to 1 after "ready", and
   back after the line with the result. Each of 300 calls of pthread_create returns EAGAIN, a later one starts the
   thread. The script counts the descriptors of the loader before and after. */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>

static void* run(void* arg) { return arg; }

int main(void)
{
  pthread_t t;
  void* value;
  char c;

  puts("ready");
  fflush(stdout);
  if (read(0, &c, 1) != 1) return 1;
  int error = pthread_create(&t, 0, run, 0);
  for (int i = 1; i < 300 && error == EAGAIN; i++)
    error = pthread_create(&t, 0, run, 0);
  printf("pthread_create: %d\n", error);
  fflush(stdout);
  if (read(0, &c, 1) != 1) return 1;
  if (error != EAGAIN) return 2;
  if (pthread_create(&t, 0, run, &c) || pthread_join(t, &value) || value != &c) return 3;
  return 0;
}
