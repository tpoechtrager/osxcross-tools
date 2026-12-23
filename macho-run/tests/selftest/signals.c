/* Signals as on Darwin. MODE (environment) picks the part:
     (none)    sigaction, signal, raise, kill, masks, pending signals, SA_SIGINFO, SA_RESETHAND, SA_NODEFER,
               SIG_IGN, sigsetjmp, abort with a handler, pthread_kill and the masks of threads
     alarm     alarm, setitimer with an interval, pause, sigsuspend; the registers of an interrupted loop
     fault     SIGSEGV, SIGBUS, SIGILL (SIGFPE on x86) to a handler: siginfo_t, the pc in the ucontext_t,
               siglongjmp out of the handler, a handler that repairs the fault and returns, a PROT_NONE page
     altstack  a stack overflow handled on the alternate stack
     host      signals of the host: SIGUSR1 and SIGTERM from another process, SIGPIPE, SIGCHLD, and the status of a
               child that a signal ended
     term      raise(SIGTERM) without a handler ends the program by the signal
     threadkill pthread_kill to a new thread that waits in usleep, 20 times
   A failed check prints a line and the program ends with its number. */
#include <errno.h>
#include <pthread.h>
#include <ptrauth.h>
#include <setjmp.h>
#include <signal.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#include <TargetConditionals.h>

#if TARGET_OS_WATCH /* the watchOS SDK marks these unavailable; the C library of the emulator has them */
extern int watch_sigaltstack(const stack_t*, stack_t*) __asm__("_sigaltstack");
extern int watch_posix_spawn(pid_t*, const char*, const posix_spawn_file_actions_t*, const posix_spawnattr_t*,
                             char* const[], char* const[]) __asm__("_posix_spawn");
#define sigaltstack watch_sigaltstack
#define posix_spawn watch_posix_spawn
#endif

static int failures;
#define CHECK(n, c)                                                                                                    \
  do {                                                                                                                 \
    if (!(c)) {                                                                                                        \
      printf("check %d failed: %s (line %d)\n", n, #c, __LINE__);                                                     \
      fflush(stdout);                                                                                                  \
      exit(n);                                                                                                         \
    }                                                                                                                  \
  } while (0)

static volatile sig_atomic_t hits, lastsig, depth, maxdepth, calls;
static volatile int info_signo, info_code, info_pid, info_uid;
static volatile uintptr_t info_addr, uc_pc;
static sigjmp_buf jb;

static void count(int sig) {
  hits++;
  lastsig = sig;
}

static uintptr_t pc_of(void* ucv) {
  ucontext_t* uc = ucv;
#if defined(__x86_64__)
  return uc->uc_mcontext->__ss.__rip;
#elif defined(__i386__)
  return uc->uc_mcontext->__ss.__eip;
#elif defined(__arm64e__)
  return (uintptr_t)arm_thread_state64_get_pc(uc->uc_mcontext->__ss);
#elif defined(__arm64__) || defined(__aarch64__)
  return (uintptr_t)uc->uc_mcontext->__ss.__pc;
#else
  return uc->uc_mcontext->__ss.__pc;
#endif
}

static void with_info(int sig, siginfo_t* si, void* uc) {
  hits++;
  lastsig = sig;
  info_signo = si->si_signo;
  info_code = si->si_code;
  info_uid = si->si_uid;
  info_pid = si->si_pid;
  info_addr = (uintptr_t)si->si_addr;
  uc_pc = pc_of(uc);
}

static void nested(int sig) {
  (void)sig;
  depth++;
  calls++;
  if (depth > maxdepth)
    maxdepth = depth;
  if (calls < 3)
    raise(SIGUSR2);
  depth--;
}

static void jump_out(int sig) {
  siglongjmp(jb, sig);
}

static volatile int thread_hits;
static void on_thread(int sig) {
  (void)sig;
  thread_hits++;
}

static void* blocked_thread(void* arg) {
  sigset_t s;
  (void)arg;
  sigemptyset(&s);
  sigaddset(&s, SIGUSR1);
  pthread_sigmask(SIG_BLOCK, &s, 0); /* this thread's mask only */
  usleep(1000);
  return 0;
}

static volatile int waiting = 1;
static void* waiter(void* arg) {
  (void)arg;
  while (waiting)
    usleep(100);
  return 0;
}

static void basics(void) {
  struct sigaction sa, old;
  sigset_t s, p;

  CHECK(1, signal(SIGUSR1, count) == SIG_DFL);
  CHECK(2, raise(SIGUSR1) == 0 && hits == 1 && lastsig == SIGUSR1);
  CHECK(3, kill(getpid(), SIGUSR1) == 0 && hits == 2);
  CHECK(4, signal(SIGUSR1, SIG_IGN) == count);
  CHECK(5, raise(SIGUSR1) == 0 && hits == 2);

  /* A blocked signal stays pending and arrives when it is unblocked, before sigprocmask returns. */
  signal(SIGUSR1, count);
  sigemptyset(&s);
  sigaddset(&s, SIGUSR1);
  CHECK(6, sigprocmask(SIG_BLOCK, &s, 0) == 0);
  raise(SIGUSR1);
  CHECK(7, hits == 2);
  CHECK(8, sigpending(&p) == 0 && sigismember(&p, SIGUSR1) == 1);
  CHECK(9, sigprocmask(SIG_UNBLOCK, &s, &old.sa_mask) == 0 && hits == 3);
  CHECK(10, sigismember(&old.sa_mask, SIGUSR1) == 1);
  CHECK(11, sigpending(&p) == 0 && !sigismember(&p, SIGUSR1));

  /* SA_SIGINFO: the info of kill(). */
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = with_info;
  sa.sa_flags = SA_SIGINFO;
  CHECK(12, sigaction(SIGUSR2, &sa, 0) == 0);
  kill(getpid(), SIGUSR2);
  CHECK(13, lastsig == SIGUSR2 && info_signo == SIGUSR2 && info_code == 0 && info_pid == getpid() && info_uid == getuid()); /* Darwin: si_code 0, not SI_USER */
  CHECK(14, sigaction(SIGUSR2, 0, &old) == 0 && old.sa_sigaction == with_info && (old.sa_flags & SA_SIGINFO));

  /* SA_RESETHAND: the second signal finds SIG_DFL; SIGCHLD's default is to ignore it. */
  sa.sa_handler = count;
  sa.sa_flags = SA_RESETHAND;
  sigaction(SIGCHLD, &sa, 0);
  hits = 0;
  raise(SIGCHLD);
  raise(SIGCHLD);
  CHECK(15, hits == 1);
  CHECK(16, sigaction(SIGCHLD, 0, &old) == 0 && old.sa_handler == SIG_DFL);

  /* Without SA_NODEFER the handler's own signal waits until it returns; with it, the handler nests. */
  sa.sa_handler = nested;
  sa.sa_flags = 0;
  sigaction(SIGUSR2, &sa, 0);
  maxdepth = depth = calls = 0;
  raise(SIGUSR2);
  CHECK(17, maxdepth == 1 && calls == 3);
  sa.sa_flags = SA_NODEFER;
  sigaction(SIGUSR2, &sa, 0);
  maxdepth = depth = calls = 0;
  raise(SIGUSR2);
  CHECK(18, maxdepth == 3 && calls == 3);

  /* sa_mask is blocked while the handler runs and restored after it. */
  CHECK(19, sigprocmask(SIG_BLOCK, 0, &s) == 0 && !sigismember(&s, SIGUSR2));

  /* siglongjmp out of a handler restores the mask of sigsetjmp; _longjmp does not touch it. */
  signal(SIGUSR1, jump_out);
  if (!sigsetjmp(jb, 1)) {
    raise(SIGUSR1);
    CHECK(20, 0);
  }
  sigprocmask(SIG_BLOCK, 0, &s);
  CHECK(21, !sigismember(&s, SIGUSR1));
  if (!sigsetjmp(jb, 0)) {
    raise(SIGUSR1);
    CHECK(22, 0);
  }
  sigprocmask(SIG_BLOCK, 0, &s);
  CHECK(23, sigismember(&s, SIGUSR1)); /* still blocked: the handler's mask */
  sigemptyset(&s);
  sigprocmask(SIG_SETMASK, &s, 0);

  /* Errors as on Darwin. */
  CHECK(24, sigaction(SIGKILL, &sa, 0) == -1 && errno == EINVAL);
  CHECK(25, sigaction(0, &sa, 0) == -1 && errno == EINVAL);
  CHECK(26, kill(getpid(), 99) == -1 && errno == EINVAL);
  CHECK(27, (sigaddset)(&s, -1) == -1 && errno == EINVAL && (sigdelset)(&s, 99) == -1 && errno == EINVAL); /* the function; the macro of <signal.h> does not check (Darwin accepts 0 and 32) */
  CHECK(28, sigprocmask(7, &s, 0) == -1 && errno == EINVAL);

  /* abort() runs a handler of SIGABRT; this one leaves with siglongjmp. */
  signal(SIGABRT, jump_out);
  if (!sigsetjmp(jb, 1)) {
    abort();
    CHECK(29, 0);
  }
  signal(SIGABRT, SIG_DFL);

  /* Threads: pthread_kill reaches the thread it names; a thread's mask is its own. */
  pthread_t t;
  signal(SIGUSR1, on_thread);
  thread_hits = 0;
  CHECK(30, pthread_create(&t, 0, waiter, 0) == 0);
  CHECK(31, pthread_kill(t, SIGUSR1) == 0);
  for (int i = 0; i < 2000 && !thread_hits; i++)
    usleep(1000);
  waiting = 0;
  pthread_join(t, 0);
  CHECK(32, thread_hits == 1);
  CHECK(33, pthread_create(&t, 0, blocked_thread, 0) == 0);
  pthread_join(t, 0);
  sigprocmask(SIG_BLOCK, 0, &s);
  CHECK(34, !sigismember(&s, SIGUSR1));
  CHECK(35, pthread_sigmask(9, &s, 0) == EINVAL);
}

/* With --native, usleep waits in the helper without the loader: the loader must interrupt that thread itself. */
static void threadkill(void) {
  signal(SIGUSR1, on_thread);
  for (int round = 0; round < 20; round++) {
    pthread_t t;

    thread_hits = 0;
    waiting = 1;
    CHECK(36, pthread_create(&t, 0, waiter, 0) == 0);
    CHECK(37, pthread_kill(t, SIGUSR1) == 0);
    for (int i = 0; i < 2000 && !thread_hits; i++)
      usleep(1000);
    waiting = 0;
    pthread_join(t, 0);
    CHECK(38, thread_hits == 1);
  }
}

/* ---- alarm ---- */
static volatile int alarms;
static void on_alarm(int sig) {
  (void)sig;
  alarms++;
}

static double busy(int n) { /* many live integer and FP registers while SIGALRM interrupts */
  double a = 1, b = 2, c = 3, d = 4;
  unsigned long x = 1, y = 2, z = 3, w = 4;
  for (int i = 0; i < n; i++) {
    a = a * 1.0000001 + b;
    b = b * 0.9999999 + c * 1e-9;
    c = c + d * 1e-9;
    d = d - a * 1e-12;
    x = x * 6364136223846793005ul + y;
    y ^= x >> 7;
    z += y * 3;
    w = w * 5 + z;
  }
  return a + b + c + d + (double)((x ^ y ^ z ^ w) & 0xffff);
}

static void timers(void) {
  struct itimerval v, o;
  sigset_t s, none;

  signal(SIGALRM, on_alarm);
  CHECK(40, alarm(1) == 0);
  CHECK(41, alarm(1) >= 1); /* the rest of the first one */
  while (!alarms)
    ;
  CHECK(42, alarms == 1);

  /* An interval timer, and a computation that it interrupts gives the same result as an undisturbed one. */
  double want = busy(3000000);
  memset(&v, 0, sizeof v);
  v.it_value.tv_usec = 2000;
  v.it_interval.tv_usec = 2000;
  alarms = 0;
  CHECK(43, setitimer(ITIMER_REAL, &v, 0) == 0);
  double got = busy(3000000);
  while (alarms < 3)
    ;
  CHECK(44, getitimer(ITIMER_REAL, &o) == 0 && o.it_interval.tv_usec == 2000);
  memset(&v, 0, sizeof v);
  setitimer(ITIMER_REAL, &v, 0);
  CHECK(45, got == want);
  CHECK(46, setitimer(ITIMER_VIRTUAL, &v, 0) == 0);

  /* setitimer stops the timer: a SIGALRM that fired before arrives at most once. macOS delivers it before the call
     returns in most runs and just after it in about 1 of 100. */
  for (int round = 0; round < 20; round++) {
    struct timeval t0, t;

    v.it_value.tv_usec = 1000;
    setitimer(ITIMER_REAL, &v, 0);
    gettimeofday(&t0, 0);
    do
      gettimeofday(&t, 0);
    while ((t.tv_sec - t0.tv_sec) * 1000000L + t.tv_usec - t0.tv_usec < 1100 + round * 50);
    v.it_value.tv_usec = 0;
    setitimer(ITIMER_REAL, &v, 0);
    alarms = 0;
    CHECK(79, busy(100000) != 0); /* used, so that the compiler keeps the call */
    CHECK(39, alarms <= 1);
    alarms = 0;
    CHECK(78, busy(100000) != 0 && alarms == 0);
  }

  /* pause and sigsuspend return after a handler. */
  alarms = 0;
  ualarm(20000, 0);
  CHECK(47, pause() == -1 && errno == EINTR && alarms == 1);
  sigemptyset(&s);
  sigaddset(&s, SIGALRM);
  sigprocmask(SIG_BLOCK, &s, 0);
  ualarm(20000, 0);
  sigemptyset(&none);
  CHECK(48, sigsuspend(&none) == -1 && errno == EINTR && alarms == 2);
  sigprocmask(SIG_BLOCK, 0, &s);
  CHECK(49, sigismember(&s, SIGALRM)); /* the mask from before sigsuspend */
}

/* ---- faults ---- */
static void on_fault(int sig, siginfo_t* si, void* uc) {
  with_info(sig, si, uc);
  siglongjmp(jb, 1);
}

/* The first argument of write_at, which holds the address of its store, points to a writable byte now: the
   store runs again and succeeds. */
static volatile char target[16];
static void repair(int sig, siginfo_t* si, void* ucv) {
  ucontext_t* uc = ucv;
  with_info(sig, si, ucv);
#if defined(__x86_64__)
  uc->uc_mcontext->__ss.__rdi = (uintptr_t)target;
#elif defined(__i386__) /* write_at loads its argument from the stack into eax */
  uc->uc_mcontext->__ss.__eax = (uintptr_t)target;
#elif defined(__arm64__) || defined(__aarch64__)
  uc->uc_mcontext->__ss.__x[0] = (uintptr_t)target;
#else
  uc->uc_mcontext->__ss.__r[0] = (uintptr_t)target;
#endif
}

static const char ro[64] = "read-only"; /* __TEXT */
/* Apple's clang specializes write_at for a constant argument; a pointer from a variable keeps the argument in a register. */
static char* volatile ro_ptr = (char*)ro;

__attribute__((noinline)) static int read_at(volatile int* p) {
  return *p;
}

__attribute__((noinline)) static void write_at(volatile char* p) {
  *p = 1;
}

__attribute__((noinline)) static void undefined(void) {
#if defined(__x86_64__) || defined(__i386__)
  __asm__ volatile("ud2");
#elif defined(__arm64__) || defined(__aarch64__)
  __asm__ volatile(".inst 0x00000000"); /* udf #0 */
#elif defined(__thumb__)
  __asm__ volatile(".inst.n 0xde00"); /* udf #0 */
#else
  __asm__ volatile(".inst 0xe7f000f0"); /* udf #0 */
#endif
}

static int in_function(uintptr_t pc, void* f) {
  uintptr_t a = (uintptr_t)ptrauth_strip(f, ptrauth_key_asia) & ~(uintptr_t)1;
  return pc >= a && pc < a + 64;
}

static void faults(void) {
  struct sigaction sa;

  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = on_fault;
  sa.sa_flags = SA_SIGINFO;
  sigaction(SIGSEGV, &sa, 0);
  sigaction(SIGBUS, &sa, 0);
  sigaction(SIGILL, &sa, 0);
  sigaction(SIGFPE, &sa, 0);

  /* Twice: siglongjmp must unblock SIGSEGV again. */
  for (int i = 0; i < 2; i++) {
    hits = 0;
    if (!sigsetjmp(jb, 1)) {
      read_at((volatile int*)(uintptr_t)(16 + i * 8));
      CHECK(50, 0);
    }
    CHECK(51, hits == 1 && info_signo == SIGSEGV && info_code == SEGV_MAPERR);
    CHECK(52, info_addr == (uintptr_t)(16 + i * 8));
    CHECK(53, in_function(uc_pc, (void*)read_at));
  }

  /* A write to a read-only page is SIGBUS on Darwin. */
  if (!sigsetjmp(jb, 1)) {
    write_at(ro_ptr + 8);
    CHECK(55, 0);
  }
  CHECK(56, lastsig == SIGBUS && info_code == BUS_ADRERR && info_addr == (uintptr_t)(ro + 8));
  CHECK(57, in_function(uc_pc, (void*)write_at));

  /* The handler changes a register in the ucontext_t and returns: sigreturn takes the registers from there. */
  sa.sa_sigaction = repair;
  sigaction(SIGBUS, &sa, 0);
  hits = 0;
  write_at(ro_ptr + 9);
  CHECK(58, hits == 1 && target[0] == 1);

  if (!sigsetjmp(jb, 1)) {
    undefined();
    CHECK(59, 0);
  }
  CHECK(60, lastsig == SIGILL && in_function(uc_pc, (void*)undefined));

  /* A page that mprotect made PROT_NONE after a read is SIGBUS (BUS_ADRERR) on Darwin: the earlier read must not
     leave it readable. */
  {
    long pg = getpagesize();
    volatile char* p = mmap(0, (size_t)pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);

    sa.sa_sigaction = on_fault;
    sigaction(SIGBUS, &sa, 0);
    CHECK(63, p != MAP_FAILED);
    p[1] = 5;
    CHECK(64, p[1] == 5 && mprotect((void*)p, (size_t)pg, PROT_NONE) == 0);
    if (!sigsetjmp(jb, 1)) {
      read_at((volatile int*)(p + 8));
      CHECK(65, 0);
    }
    CHECK(66, lastsig == SIGBUS && info_code == BUS_ADRERR && info_addr == (uintptr_t)(p + 8));
    munmap((void*)p, (size_t)pg);
  }

#if defined(__x86_64__) || defined(__i386__)
  {
    volatile int zero = 0;
    if (!sigsetjmp(jb, 1)) {
      volatile int r = 7 / zero;
      (void)r;
      CHECK(61, 0);
    }
    CHECK(62, lastsig == SIGFPE && info_code == FPE_INTDIV);
  }
#endif
}

/* ---- alternate stack ---- */
static char* alt;
static volatile uintptr_t handler_sp;
static void on_overflow(int sig) {
  char here;
  (void)sig;
  handler_sp = (uintptr_t)&here;
  siglongjmp(jb, 1);
}

__attribute__((noinline)) static int recurse(volatile char* p) {
  volatile char buf[1024];
  buf[0] = *p;
  return recurse(buf) + buf[1];
}

static void altstack(void) {
  stack_t ss, old;
  struct sigaction sa;

  alt = malloc(SIGSTKSZ);
  ss.ss_sp = alt;
  ss.ss_size = SIGSTKSZ;
  ss.ss_flags = 0;
  CHECK(70, sigaltstack(&ss, 0) == 0);
  CHECK(71, sigaltstack(0, &old) == 0 && old.ss_sp == alt && old.ss_size == SIGSTKSZ && !(old.ss_flags & SS_ONSTACK));
  ss.ss_size = 100;
  CHECK(72, sigaltstack(&ss, 0) == -1 && errno == ENOMEM);
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = on_overflow;
  sa.sa_flags = SA_ONSTACK;
  sigaction(SIGSEGV, &sa, 0);
  sigaction(SIGBUS, &sa, 0);
  if (!sigsetjmp(jb, 1)) {
    char c = 0;
    recurse(&c);
    CHECK(73, 0);
  }
  CHECK(74, handler_sp >= (uintptr_t)alt && handler_sp < (uintptr_t)alt + SIGSTKSZ);
}

/* ---- signals from the host ---- */
static int run(const char* cmd) {
  pid_t pid;
  int st;
  char* argv[] = {"sh", "-c", (char*)cmd, 0};
  if (posix_spawn(&pid, "/bin/sh", 0, 0, argv, 0) != 0)
    return -1;
  while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
    ;
  return st;
}

static volatile int got_usr1, got_term, got_pipe, got_chld;
static void on_host(int sig) {
  if (sig == SIGUSR1)
    got_usr1++;
  if (sig == SIGTERM)
    got_term++;
  if (sig == SIGPIPE)
    got_pipe++;
  if (sig == SIGCHLD)
    got_chld++;
}

static void host(void) {
  char cmd[64];
  int fds[2], st;

  signal(SIGUSR1, on_host);
  signal(SIGTERM, on_host);
  snprintf(cmd, sizeof cmd, "kill -USR1 %d", (int)getpid());
  CHECK(80, run(cmd) == 0);
  for (int i = 0; i < 5000 && !got_usr1; i++)
    usleep(1000);
  CHECK(81, got_usr1 == 1);
  snprintf(cmd, sizeof cmd, "kill -TERM %d", (int)getpid());
  run(cmd);
  for (int i = 0; i < 5000 && !got_term; i++)
    usleep(1000);
  CHECK(82, got_term == 1);

  /* SIGPIPE with a handler: write fails with EPIPE after the handler ran. */
  signal(SIGPIPE, on_host);
  CHECK(83, pipe(fds) == 0);
  close(fds[0]);
  CHECK(84, write(fds[1], "x", 1) == -1);
  for (int i = 0; i < 5000 && !got_pipe; i++)
    usleep(1000);
  CHECK(85, got_pipe == 1);
  close(fds[1]);

  /* SIGCHLD when a child ends. */
  signal(SIGCHLD, on_host);
  run("exit 0");
  for (int i = 0; i < 5000 && !got_chld; i++)
    usleep(1000);
  CHECK(86, got_chld >= 1);
  signal(SIGCHLD, SIG_DFL);

  /* The status of a child that a signal ended has Darwin's number. */
  st = run("kill -USR1 $$");
  CHECK(87, WIFSIGNALED(st) && WTERMSIG(st) == SIGUSR1);
  st = run("kill -BUS $$");
  CHECK(88, WIFSIGNALED(st) && WTERMSIG(st) == SIGBUS);
}

int main(void) {
  const char* mode = getenv("MODE") ? getenv("MODE") : "";

  setvbuf(stdout, 0, _IONBF, 0);
  if (!strcmp(mode, "alarm"))
    timers();
  else if (!strcmp(mode, "fault"))
    faults();
  else if (!strcmp(mode, "altstack"))
    altstack();
  else if (!strcmp(mode, "host"))
    host();
  else if (!strcmp(mode, "threadkill"))
    threadkill();
  else if (!strcmp(mode, "term")) {
    raise(SIGTERM);
    return 1;
  } else
    basics();
  printf("signals %s: ok\n", mode);
  return failures;
}
