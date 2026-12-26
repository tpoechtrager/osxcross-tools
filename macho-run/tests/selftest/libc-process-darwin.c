/* QoS classes, daemon, getsubopt, psignal and malloc_type_*. libc-process-darwin.expected is the output on macOS 26. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#if __has_include(<sys/qos.h>)
#include <pthread/qos.h>
#else /* old SDKs */
typedef unsigned qos_class_t;
#define QOS_CLASS_USER_INITIATED 0x19
#define QOS_CLASS_UTILITY 0x11
#define QOS_CLASS_BACKGROUND 0x09
#define QOS_CLASS_UNSPECIFIED 0
extern qos_class_t qos_class_self(void), qos_class_main(void);
extern int pthread_set_qos_class_self_np(qos_class_t, int);
extern int pthread_get_qos_class_np(pthread_t, qos_class_t*, int*);
extern int pthread_attr_set_qos_class_np(pthread_attr_t*, qos_class_t, int);
extern int pthread_attr_get_qos_class_np(pthread_attr_t*, qos_class_t*, int*);
extern void* pthread_override_qos_class_start_np(pthread_t, qos_class_t, int);
extern int pthread_override_qos_class_end_np(void*);
#endif

/* fork is marked unavailable on watchOS. */
extern pid_t mrun_fork(void) __asm("_fork");
extern int mrun_daemon(int, int) __asm("_daemon$1050");
extern void* malloc_type_malloc(size_t, unsigned long long);
extern void* malloc_type_calloc(size_t, size_t, unsigned long long);
extern void* malloc_type_realloc(void*, size_t, unsigned long long);
extern void* malloc_type_valloc(size_t, unsigned long long);
extern void* malloc_type_aligned_alloc(size_t, size_t, unsigned long long);
extern int malloc_type_posix_memalign(void**, size_t, size_t, unsigned long long);
extern void malloc_type_free(void*, unsigned long long);

static void show(const char* what, pthread_t t) {
  qos_class_t c = 99;
  int p = 99, e = pthread_get_qos_class_np(t, &c, &p);

  printf("%s: get %d class %#x priority %d\n", what, e, c, p);
}

static void* plain(void* a) {
  printf("thread self %#x main %#x\n", qos_class_self(), qos_class_main());
  show("thread", pthread_self());
  show("main from thread", (pthread_t)a);
  return 0;
}

static void* child_of_set(void* a) {
  printf("%s self %#x\n", (char*)a, qos_class_self());
  return 0;
}

static void* setter(void* a) {
  pthread_t t;
  int e;

  printf("attr thread self %#x\n", qos_class_self());
  show("attr thread", pthread_self());
  e = pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, -5);
  printf("set utility %d self %#x\n", e, qos_class_self());
  show("after set", pthread_self());
  printf("set bad class %d\n", pthread_set_qos_class_self_np(0x14, 0));
  printf("set unspecified %d\n", pthread_set_qos_class_self_np(QOS_CLASS_UNSPECIFIED, 0));
  printf("set priority 1 %d\n", pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 1));
  printf("set priority -16 %d\n", pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, -16));
  printf("after bad self %#x\n", qos_class_self());
  pthread_create(&t, 0, child_of_set, "created by utility thread");
  pthread_join(t, 0);
  return a;
}

static void* opted_out(void* a) {
  struct sched_param sp = {20};

  printf("set maintenance %d", pthread_set_qos_class_self_np(0x05, 0));
  printf(" self %#x\n", qos_class_self());
  printf("setschedparam %d\n", pthread_setschedparam(pthread_self(), SCHED_OTHER, &sp));
  int e = pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
  printf("then self %#x set %d\n", qos_class_self(), e);
  show("opted out", pthread_self());
  return a;
}

static void run(const char* what, pthread_attr_t* a) {
  pthread_t t;

  pthread_create(&t, a, child_of_set, (void*)what);
  pthread_join(t, 0);
  pthread_attr_destroy(a);
}

static void* set_utility(void* a) {
  int e = pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);

  printf("%s: set %d self %#x\n", (char*)a, e, qos_class_self());
  return 0;
}

static void try_set(const char* what, pthread_attr_t* a) {
  pthread_t t;

  pthread_create(&t, a, set_utility, (void*)what);
  pthread_join(t, 0);
  pthread_attr_destroy(a);
}

static void attributes(void) {
  static const struct {
    int qos, priority;
  } cases[] = {{0x14, 0}, {0, 0}, {0, -2}, {0x21, 1}, {0x21, -16}, {0x05, 0}, {0x100, 0}, {0x19, -15}};
  struct sched_param sp = {20};
  pthread_attr_t a;
  pthread_t t;

  for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++) {
    qos_class_t c = 99;
    int p = 99;

    pthread_attr_init(&a);
    pthread_attr_set_qos_class_np(&a, QOS_CLASS_UTILITY, -1);
    int e = pthread_attr_set_qos_class_np(&a, cases[i].qos, cases[i].priority);
    pthread_attr_get_qos_class_np(&a, &c, &p);
    printf("attr %#x %d: %d class %#x priority %d\n", cases[i].qos, cases[i].priority, e, c, p);
    run("  its thread", &a);
  }

  pthread_attr_init(&a);
  pthread_attr_setschedparam(&a, &sp);
  run("attr with schedparam", &a);
  pthread_attr_init(&a);
  pthread_attr_setschedpolicy(&a, SCHED_RR);
  run("attr with policy", &a);
  pthread_attr_init(&a);
  pthread_attr_setstacksize(&a, 1 << 20);
  run("attr with stack size", &a);
  pthread_attr_init(&a);
  pthread_attr_set_qos_class_np(&a, 0, 0);
  try_set("attr unspecified", &a);
  pthread_attr_init(&a);
  pthread_attr_setschedparam(&a, &sp);
  printf("class after schedparam %d\n", pthread_attr_set_qos_class_np(&a, QOS_CLASS_USER_INITIATED, 0));
  try_set("attr schedparam", &a);
  printf("override unspecified %d\n", pthread_override_qos_class_start_np(pthread_self(), 0, 0) != 0);
  printf("override priority 1 %d\n", pthread_override_qos_class_start_np(pthread_self(), 0x15, 1) != 0);
  pthread_create(&t, 0, opted_out, 0);
  pthread_join(t, 0);
}

static void qos(void) {
  pthread_attr_t a;
  pthread_t t;
  qos_class_t c = 99;
  int p = 99, e;

  printf("main self %#x main %#x\n", qos_class_self(), qos_class_main());
  show("main", pthread_self());
  pthread_create(&t, 0, plain, (void*)pthread_self());
  pthread_join(t, 0);
  pthread_attr_init(&a);
  e = pthread_attr_get_qos_class_np(&a, &c, &p);
  printf("default attr %d class %#x priority %d\n", e, c, p);
  printf("attr set bad class %d\n", pthread_attr_set_qos_class_np(&a, 0x14, 0));
  printf("attr set unspecified %d\n", pthread_attr_set_qos_class_np(&a, QOS_CLASS_UNSPECIFIED, 0));
  printf("attr set priority 1 %d\n", pthread_attr_set_qos_class_np(&a, QOS_CLASS_BACKGROUND, 1));
  printf("attr set background %d\n", pthread_attr_set_qos_class_np(&a, QOS_CLASS_BACKGROUND, -3));
  c = 99, p = 99;
  e = pthread_attr_get_qos_class_np(&a, &c, &p);
  printf("set attr %d class %#x priority %d\n", e, c, p);
  pthread_create(&t, &a, setter, 0);
  pthread_join(t, 0);
  pthread_attr_destroy(&a);
  void* o = pthread_override_qos_class_start_np(pthread_self(), QOS_CLASS_USER_INITIATED, 0);
  printf("override %d end %d\n", o != 0, o ? pthread_override_qos_class_end_np(o) : -1);
  printf("override changes self %#x\n", qos_class_self());
  errno = 0;
  o = pthread_override_qos_class_start_np(pthread_self(), 0x14, 0);
  printf("override bad class %d\n", o != 0);
  printf("main set %d", pthread_set_qos_class_self_np(QOS_CLASS_USER_INITIATED, 0));
  printf(" self %#x main %#x\n", qos_class_self(), qos_class_main());
}

static void subopt(const char* text) {
  char* const tokens[] = {"ro", "rw", "size", 0};
  char buffer[64], *p = buffer, *value;

  strcpy(buffer, text);
  printf("getsubopt '%s':", text);

  for (int i = 0; *p && i < 8; i++) {
    int r = getsubopt(&p, tokens, &value);

    printf(" [%d value %s suboptarg %s at %d]", r, value ? value : "(null)", suboptarg ? suboptarg : "(null)",
           (int)(p - buffer));
  }

  char* v = "x";
  int r = getsubopt(&p, tokens, &v);
  printf(" end %d value %s\n", r, v ? v : "(null)");
}

static void signals(void) {
  static const int numbers[] = {-1, 0, 1, 2, 6, 9, 11, 15, 29, 30, 31, 32, 33, 100};
  int fds[2], saved = dup(2);

  pipe(fds);
  fflush(stdout);

  for (unsigned i = 0; i < sizeof numbers / sizeof *numbers; i++) {
    char out[128] = "";

    dup2(fds[1], 2);
    psignal(numbers[i], i & 1 ? "pre" : i & 2 ? "" : 0);
    dup2(saved, 2);
    ssize_t n = read(fds[0], out, sizeof out - 1);
    printf("psignal %d: %.*s", numbers[i], (int)(n > 0 ? n : 0), out);
  }
}

static void daemons(int nochdir, int noclose) {
  int fds[2], status = 0;
  char out[256] = "";

  pipe(fds);
  fcntl(fds[1], F_DUPFD, 10);
  fflush(stdout);
  pid_t before = mrun_fork();

  if (!before) {
    int in[2];

    pipe(in);
    dup2(in[0], 0);
    signal(SIGHUP, SIG_DFL);
    pid_t first = getpid();
    int r = mrun_daemon(nochdir, noclose);
    struct stat s, null;
    struct sigaction sa;
    char cwd[256];
    int devnull = 0;

    stat("/dev/null", &null);
    for (int i = 0; i < 3; i++)
      devnull |= (!fstat(i, &s) && S_ISCHR(s.st_mode) && s.st_rdev == null.st_rdev) << i;
    sigaction(SIGHUP, 0, &sa);
    getcwd(cwd, sizeof cwd);
    int n = snprintf(out, sizeof out, "r %d new process %d session leader %d group leader %d root %d null %d hup %d", r,
                     getpid() != first, getsid(0) == getpid(), getpgrp() == getpid(), !strcmp(cwd, "/"), devnull,
                     sa.sa_handler == SIG_DFL);
    write(fds[1], out, n);
    _exit(0);
  }

  close(fds[1]);
  close(10);
  waitpid(before, &status, 0);
  ssize_t n = read(fds[0], out, sizeof out - 1);
  printf("daemon(%d, %d): parent status %d, %.*s\n", nochdir, noclose, status, (int)(n > 0 ? n : 0), out);
  close(fds[0]);
}

#define ALLOC(label, call)                                              \
  do {                                                                  \
    errno = 0;                                                          \
    void* p_ = call;                                                    \
    printf("%s: %d errno %d\n", label, p_ != 0, p_ ? 0 : errno);        \
    free(p_);                                                           \
  } while (0)

static void allocations(void) {
  size_t huge = (size_t)-1 / 2;
  void* p;
  int e;

  ALLOC("malloc 0", malloc_type_malloc(0, 1));
  ALLOC("malloc huge", malloc_type_malloc(huge, 1));
  ALLOC("calloc 0", malloc_type_calloc(0, 8, 1));
  ALLOC("calloc overflow", malloc_type_calloc(huge, 4, 1));
  ALLOC("realloc null", malloc_type_realloc(0, 8, 1));
  ALLOC("realloc 0", malloc_type_realloc(malloc(8), 0, 1));
  ALLOC("realloc huge", malloc_type_realloc(0, huge, 1));
  ALLOC("valloc", malloc_type_valloc(8, 1));
  ALLOC("aligned 16 32", malloc_type_aligned_alloc(16, 32, 1));
  ALLOC("aligned 16 17", malloc_type_aligned_alloc(16, 17, 1));
  ALLOC("aligned 3 9", malloc_type_aligned_alloc(3, 9, 1));
  ALLOC("aligned 24 48", malloc_type_aligned_alloc(24, 48, 1));
  ALLOC("aligned 2 8", malloc_type_aligned_alloc(2, 8, 1));
  ALLOC("aligned 0 8", malloc_type_aligned_alloc(0, 8, 1));
  ALLOC("aligned 64 0", malloc_type_aligned_alloc(64, 0, 1));

  for (unsigned i = 0; i < 6; i++) {
    static const size_t aligns[] = {0, 2, 3, 8, 24, 4096};

    p = (void*)1;
    errno = 0;
    e = malloc_type_posix_memalign(&p, aligns[i], 10, 1);
    printf("posix_memalign %zu: %d errno %d kept %d\n", aligns[i], e, errno, p == (void*)1);
    if (!e)
      malloc_type_free(p, 1);
  }

  malloc_type_free(0, 1);
}

int main(void) {
  setvbuf(stdout, 0, _IONBF, 0);
  qos();
  attributes();
  const char* texts[] = {"ro,rw", "size=10,ro", "size=,rw", "bogus,size=a=b", "bogus=1", ",ro", "ro,,rw", "=5", " ro, rw",
                         "ro rw", "ro=", ""};
  for (unsigned i = 0; i < sizeof texts / sizeof *texts; i++)
    subopt(texts[i]);
  signals();
  daemons(0, 0);
  daemons(1, 0);
  daemons(0, 1);
  daemons(1, 1);
  allocations();
  return 0;
}
