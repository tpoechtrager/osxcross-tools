// sigsetjmp saves the signal mask of the thread, and siglongjmp sets it again, after everything that changes the mask:
// sigprocmask, signal handlers and their end, sigsuspend, pselect, the start of a thread, fork, vfork and the start of a
// program. With EXPECT=shared (native x86_64 with real threads) both read a copy of the mask that the loader keeps.
#include <errno.h>
#include <mach/mach.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <TargetConditionals.h>
#include <time.h>
#include <unistd.h>

#define CHECK(cond)                                                                       \
  do {                                                                                    \
    if (!(cond)) {                                                                        \
      fprintf(stderr, "signal-mask-jumps: line %d: %s\n", __LINE__, #cond);               \
      _exit(1);                                                                           \
    }                                                                                     \
  } while (0)
#define BIT(s) (1u << ((s) - 1))

extern char** environ;

static sigset_t set_to(sigset_t m) {
  sigset_t old;

  CHECK(sigprocmask(SIG_SETMASK, &m, &old) == 0);
  return old;
}

// The mask that sigsetjmp saves now: siglongjmp sets it when the mask is another one.
static sigset_t saved(void) {
  sigjmp_buf b;
  sigset_t now;
  volatile sigset_t before;

  sigprocmask(SIG_BLOCK, NULL, &now);
  before = now;
  if (sigsetjmp(b, 1) == 0) {
    set_to(now ^ BIT(SIGWINCH));
    siglongjmp(b, 1);
  }
  sigprocmask(SIG_BLOCK, NULL, &now);
  CHECK(now == before); // of the loader
  return now;
}

static void check(sigset_t want, int line) {
  sigset_t is = saved();

  if (is != want) {
    fprintf(stderr, "signal-mask-jumps: line %d: the mask is %x instead of %x\n", line, is, want);
    _exit(1);
  }
}
#define MASK(want) check(want, __LINE__)

static sigjmp_buf out;
static volatile sigset_t in_handler;
static volatile int leave;

static void handler(int sig) {
  (void)sig;
  in_handler = saved();
  if (leave)
    siglongjmp(out, 1);
}

static void change_after(int sig, siginfo_t* si, void* uc) {
  (void)sig;
  (void)si;
  ((ucontext_t*)uc)->uc_sigmask = BIT(SIGIO);
}

static void handle(int sig, int flags, sigset_t mask) {
  struct sigaction a;

  memset(&a, 0, sizeof a);
  a.sa_handler = handler;
  a.sa_mask = mask;
  a.sa_flags = flags;
  CHECK(sigaction(sig, &a, NULL) == 0);
}

static void handlers(void) {
  // A handler that returns, and one that is left with siglongjmp.
  for (leave = 0; leave < 2; leave++) {
    set_to(BIT(SIGHUP));
    handle(SIGUSR1, 0, BIT(SIGUSR2));
    if (sigsetjmp(out, 1) == 0)
      raise(SIGUSR1);
    CHECK(in_handler == (BIT(SIGHUP) | BIT(SIGUSR1) | BIT(SIGUSR2)));
    MASK(BIT(SIGHUP));

    // Without a mask in the buffer, that of the handler stays.
    if (sigsetjmp(out, 0) == 0)
      raise(SIGUSR1);
    MASK(leave ? BIT(SIGHUP) | BIT(SIGUSR1) | BIT(SIGUSR2) : BIT(SIGHUP));
    set_to(BIT(SIGHUP));
    if (_setjmp(out) == 0)
      raise(SIGUSR1);
    MASK(leave ? BIT(SIGHUP) | BIT(SIGUSR1) | BIT(SIGUSR2) : BIT(SIGHUP));

    set_to(0);
    handle(SIGUSR1, SA_NODEFER, 0);
    if (sigsetjmp(out, 1) == 0)
      raise(SIGUSR1);
    CHECK(in_handler == 0);
    MASK(0);
  }

  // A fault.
  char* page = mmap(NULL, 65536, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
  CHECK(page != MAP_FAILED);
  leave = 1;
  set_to(BIT(SIGALRM));
  handle(SIGSEGV, 0, BIT(SIGUSR2));
  handle(SIGBUS, 0, BIT(SIGUSR2));
  for (int i = 0; i < 3; i++) {
    in_handler = 0;
    if (sigsetjmp(out, 1) == 0)
      *(volatile char*)page = 1;
    CHECK((in_handler & ~(BIT(SIGSEGV) | BIT(SIGBUS))) == (BIT(SIGALRM) | BIT(SIGUSR2)));
    CHECK(in_handler & (BIT(SIGSEGV) | BIT(SIGBUS)));
    MASK(BIT(SIGALRM));
  }

  // The handler changes the mask for the time after it.
  struct sigaction a;
  memset(&a, 0, sizeof a);
  a.sa_sigaction = change_after;
  a.sa_flags = SA_SIGINFO;
  CHECK(sigaction(SIGUSR1, &a, NULL) == 0);
  set_to(0);
  raise(SIGUSR1);
  MASK(BIT(SIGIO));
  set_to(0);
}

static void waits(void) {
  sigset_t during = BIT(SIGURG), old = BIT(SIGUSR1) | BIT(SIGHUP);

  for (leave = 0; leave < 2; leave++) {
    handle(SIGUSR1, 0, 0);
    set_to(old);
    raise(SIGUSR1);
    if (sigsetjmp(out, 1) == 0)
      CHECK(sigsuspend(&during) == -1 && errno == EINTR);
    CHECK(in_handler == (during | BIT(SIGUSR1)));
    MASK(old);

    struct timespec none = {0, 1000000};
    CHECK(pselect(0, NULL, NULL, NULL, &none, &during) == 0);
    MASK(old);
  }

  // siglongjmp to a mask that lets a pending signal in: it arrives before the program goes on.
  leave = 0;
  set_to(0);
  if (sigsetjmp(out, 1) == 0) {
    set_to(old);
    raise(SIGUSR1);
    in_handler = 0;
    siglongjmp(out, 1);
  }
  CHECK(in_handler == BIT(SIGUSR1));
  MASK(0);
}

static void* thread(void* want) {
  sigset_t m = (sigset_t)(unsigned long)want;
  sigjmp_buf b;

  if (sigsetjmp(b, 1) == 0) { // before the first system call
    set_to(m ^ BIT(SIGWINCH));
    siglongjmp(b, 1);
  }
  MASK(m);
  for (int i = 0; i < 100; i++) { // the masks of the threads do not mix
    set_to(m + i);
    MASK(m + i);
  }
  return want;
}

static void* waiting(void* a) {
  while (!__atomic_load_n((int*)a, __ATOMIC_SEQ_CST))
    usleep(1000);
  return NULL;
}

// Changes its mask while the creator makes no system call, which would renew the copy of the creator's mask.
static int other_mask, seen;
static void* changing(void* a) {
  set_to(BIT(SIGWINCH));
  __atomic_store_n(&other_mask, 1, __ATOMIC_SEQ_CST);
  while (!__atomic_load_n(&seen, __ATOMIC_SEQ_CST))
    usleep(1000);
  return waiting(a);
}

#if !TARGET_OS_WATCH // no thread_suspend
// Stops the thread A while that waits for this one: the loader finds the state of its wait in the record.
static void* suspending(void* a) {
  mach_port_t port = pthread_mach_thread_np((pthread_t)a);

  usleep(20000);
  CHECK(thread_suspend(port) == KERN_SUCCESS && thread_resume(port) == KERN_SUCCESS);
  return NULL;
}
#endif

static void child(void) {
  int st;

  MASK(BIT(SIGHUP));
  set_to(BIT(SIGIO));
  MASK(BIT(SIGIO));

  // More threads than the parent had: none gets the record of this one.
  pthread_t t[12], one;
  sigjmp_buf b;
  int end = 0;
  for (int i = 0; i < 12; i++) {
    other_mask = seen = 0;
    CHECK(pthread_create(&t[i], NULL, changing, &end) == 0);
    while (!__atomic_load_n(&other_mask, __ATOMIC_SEQ_CST))
      ;
    if (sigsetjmp(b, 1) == 0) {
      set_to(0);
      siglongjmp(b, 1);
    }
    MASK(BIT(SIGIO));
    __atomic_store_n(&seen, 1, __ATOMIC_SEQ_CST);
    CHECK(pthread_create(&one, NULL, thread, (void*)(unsigned long)BIT(SIGIO)) == 0 && pthread_join(one, NULL) == 0);
    MASK(BIT(SIGIO));
  }
  __atomic_store_n(&end, 1, __ATOMIC_SEQ_CST);
  for (int i = 0; i < 12; i++)
    CHECK(pthread_join(t[i], NULL) == 0);

#if !TARGET_OS_WATCH
  CHECK(pthread_create(&one, NULL, suspending, (void*)pthread_self()) == 0 && pthread_join(one, NULL) == 0);
  MASK(BIT(SIGIO));
#endif

  // A signal finds the thread while it waits.
  handle(SIGALRM, 0, 0);
  leave = 0;
  in_handler = 0;
  ualarm(20000, 0);
  CHECK(sleep(60) > 0 && in_handler == (BIT(SIGIO) | BIT(SIGALRM)));
  MASK(BIT(SIGIO));

  // The same in a wait inside the C library.
  pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
  pthread_cond_t c = PTHREAD_COND_INITIALIZER;
  struct timespec until;
  in_handler = 0;
  clock_gettime(CLOCK_REALTIME, &until);
  until.tv_sec += 20;
  pthread_mutex_lock(&m);
  ualarm(20000, 0);
  while (!in_handler && pthread_cond_timedwait(&c, &m, &until) == 0)
    ;
  pthread_mutex_unlock(&m);
  CHECK(time(NULL) < until.tv_sec - 2); // the handler ends the wait
  CHECK(in_handler == (BIT(SIGIO) | BIT(SIGALRM)));
  MASK(BIT(SIGIO));

  pid_t pid = fork();
  if (pid == 0) {
    MASK(BIT(SIGIO));
    _exit(8);
  }
  CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 8);
  _exit(7);
}

static void* processes(void* self) {
  int st;
  pid_t pid;

  set_to(BIT(SIGHUP));
  MASK(BIT(SIGHUP));
  for (int i = 0; i < 3; i++) {
    pid = fork();
    if (pid == 0)
      child();
    CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 7);
    MASK(BIT(SIGHUP));

    // The child of vfork has a mask of its own, though it can use the memory of the parent.
    pid = vfork();
    if (pid == 0) {
      sigset_t m = saved();

      set_to(BIT(SIGURG));
      _exit(m == BIT(SIGHUP) && saved() == BIT(SIGURG) ? 9 : 10);
    }
    CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 9);
    MASK(BIT(SIGHUP));

    char* args[] = {self, "started", NULL};
    pid = vfork();
    if (pid == 0) {
      execve(self, args, environ);
      _exit(127);
    }
    CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);
  }
  return NULL;
}

int main(int argc, char** argv) {
  if (argc == 2 && !strcmp(argv[1], "started")) {
    MASK(BIT(SIGHUP));
    return 0;
  }

#ifdef __x86_64__
  extern int mrun_mask_shared;
  const char* expect = getenv("EXPECT");
  CHECK(mrun_mask_shared == (expect && !strcmp(expect, "shared")));
#endif
  MASK(0);
  set_to(BIT(SIGHUP) | BIT(SIGIO));
  MASK(BIT(SIGHUP) | BIT(SIGIO));
  set_to(0);
  handlers();
  waits();

  pthread_t t[8];
  for (int i = 0; i < 8; i++) {
    set_to((sigset_t)i << 20);
    CHECK(pthread_create(&t[i], NULL, thread, (void*)((unsigned long)i << 20)) == 0);
  }
  for (int i = 0; i < 8; i++)
    CHECK(pthread_join(t[i], NULL) == 0);
  set_to(0);

  // The processes start from a thread that is not the first one, once with others that go on.
  int end = 0;
  for (int i = 0; i < 4; i++)
    CHECK(pthread_create(&t[i], NULL, waiting, &end) == 0);
  CHECK(pthread_create(&t[4], NULL, processes, argv[0]) == 0 && pthread_join(t[4], NULL) == 0);
  __atomic_store_n(&end, 1, __ATOMIC_SEQ_CST);
  for (int i = 0; i < 4; i++)
    CHECK(pthread_join(t[i], NULL) == 0);
  processes(argv[0]);
  puts("signal-mask-jumps: ok");
  return 0;
}
