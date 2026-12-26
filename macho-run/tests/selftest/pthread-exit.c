/* The end of the last thread of a process is exit(0): the atexit handlers run on it, after its thread-specific
   destructors, and the streams are written out. Each case runs in a child of fork whose stdout is a pipe, so that
   nothing is written without that flush.
   The output of the cases up to fork-main is that of macOS 27.3.1. The last three were not run there, but for
   handler-thread: that program crashes on macOS, and here it only has to finish its handler. */
#include <dispatch/dispatch.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <TargetConditionals.h>
#if TARGET_OS_WATCH /* the watchOS SDK marks fork unavailable; the C library of the emulator has it */
extern pid_t watch_fork(void) __asm__("_fork");
#define fork watch_fork
#endif

static pthread_t main_thread;
static pthread_key_t key;

static void handler(void) {
  printf("handler main_np=%d self_is_main=%d tsd=%d\n", pthread_main_np(), pthread_equal(pthread_self(), main_thread),
         pthread_getspecific(key) != NULL);
}

static void destructor(void* v) {
  printf("destructor %s\n", (char*)v);
}

static void cleanup(void* v) {
  printf("cleanup %s\n", (char*)v);
}

/* Ends after the main thread: by returning from its start function, or with pthread_exit. */
static void* late(void* arg) {
  usleep(100000);
  pthread_setspecific(key, "late");
  printf("late ends\n");
  if (arg)
    pthread_exit((void*)5);
  return (void*)5;
}

static void* joins_main(void* arg) {
  void* r = NULL;
  int e = pthread_join(main_thread, &r);

  (void)arg;
  printf("join %d %p\n", e, r);
  return NULL;
}

static void* forks(void* arg) {
  pid_t p;
  int s = -1;

  (void)arg;
  p = fork();
  if (!p) {
    printf("child thread returns\n");
    return NULL;
  }
  waitpid(p, &s, 0);
  printf("child status %d\n", s);
  fflush(stdout);
  exit(0);
}

static volatile int go;

static void* twin(void* arg) {
  (void)arg;
  while (!go)
    ;
  return NULL;
}

static void* sleeps(void* arg) {
  (void)arg;
  usleep(100000);
  printf("thread of the handler ran\n");
  return NULL;
}

static void starts_thread(void) {
  pthread_t t;

  pthread_create(&t, NULL, sleeps, NULL);
  pthread_join(t, NULL);
  printf("handler joined\n");
}

static void in_child(const char* c) {
  pthread_t t, u;
  pthread_attr_t detached;

  atexit(handler);
  pthread_setspecific(key, "main");
  pthread_attr_init(&detached);
  pthread_attr_setdetachstate(&detached, PTHREAD_CREATE_DETACHED);
  if (!strcmp(c, "only")) {
    printf("buffered\n");
    pthread_cleanup_push(cleanup, "main");
    pthread_exit((void*)3);
    pthread_cleanup_pop(0);
  } else if (!strcmp(c, "detached")) {
    pthread_create(&t, &detached, late, NULL);
    pthread_exit((void*)3);
  } else if (!strcmp(c, "joinable")) {
    pthread_create(&t, NULL, late, "exit");
    pthread_exit(NULL);
  } else if (!strcmp(c, "unjoined")) {
    pthread_create(&t, NULL, late, NULL);
    usleep(300000);
    printf("main ends\n");
    pthread_exit(NULL);
  } else if (!strcmp(c, "join-main")) {
    pthread_create(&t, NULL, joins_main, NULL);
    pthread_exit((void*)7);
  } else if (!strcmp(c, "fork-thread")) {
    pthread_create(&t, NULL, forks, NULL);
    pthread_join(t, NULL);
  } else if (!strcmp(c, "fork-main")) {
    pid_t p = fork();
    int s = -1;

    if (!p) {
      printf("child ends\n");
      pthread_exit(NULL);
    }
    waitpid(p, &s, 0);
    printf("child status %d\n", s);
    exit(0);
  } else if (!strcmp(c, "twins")) {
    pthread_create(&t, NULL, twin, NULL);
    pthread_create(&u, &detached, twin, NULL);
    go = 1;
    pthread_exit(NULL);
  } else if (!strcmp(c, "dispatch")) {
    /* libdispatch without a worker thread */
    static dispatch_once_t once;

    dispatch_once(&once, ^{
      printf("once\n");
    });
    dispatch_sync(dispatch_queue_create("q", NULL), ^{
      printf("sync\n");
    });
    pthread_exit(NULL);
  } else if (!strcmp(c, "handler-thread")) {
    atexit(starts_thread);
    pthread_exit(NULL);
  }
  exit(2);
}

/* Runs case C and copies what it wrote. */
static void run(const char* c, int quiet) {
  static char out[4096];
  size_t n = 0;
  ssize_t r;
  int fd[2], status = -1;
  pid_t p;

  fflush(stdout);
  if (pipe(fd))
    exit(1);
  p = fork();
  if (!p) {
    dup2(fd[1], 1);
    close(fd[0]);
    close(fd[1]);
    in_child(c);
  }
  close(fd[1]);
  while (n < sizeof out - 1 && (r = read(fd[0], out + n, sizeof out - 1 - n)) > 0)
    n += r;
  out[n] = 0;
  close(fd[0]);
  waitpid(p, &status, 0);
  if (quiet) {
    /* Which thread ends last differs: only the status and that there is one handler are fixed. */
    const char* h = strstr(out, "handler ");

    if (!status && h && !strstr(h + 1, "handler "))
      return;
  }
  printf("== %s status %d\n%s", c, status, out);
}

int main(void) {
  static const char* const cases[] = {"only",     "detached",  "joinable",    "unjoined", "join-main",
                                      "fork-thread", "fork-main", "dispatch", "handler-thread"};

  main_thread = pthread_self();
  pthread_key_create(&key, destructor);
  for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++)
    run(cases[i], 0);
  for (int i = 0; i < 20; i++)
    run("twins", 1);
  printf("done\n");
  return 0;
}
