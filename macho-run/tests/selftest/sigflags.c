/* Signal semantics of one process, compared with macOS 26 (sigflags.expected is its output): the flags and masks
   of sigaction, the mask while a handler runs, SA_NODEFER and SA_RESETHAND, the order of signals that become
   deliverable at once, raise in a handler, pending and ignored signals, sigwait, sigsuspend, sigaltstack, the
   siginfo_t of kill, raise, pthread_kill and the timer, the ucontext_t that a handler sees, a handler that changes
   the pc, and the errors of the calls. */
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <setjmp.h>
#include <mach/mach.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>
#include <TargetConditionals.h>

#if TARGET_OS_WATCH /* the watchOS SDK marks sigaltstack unavailable; the C library of the emulator has it */
extern int watch_sigaltstack(const stack_t*, stack_t*) __asm__("_sigaltstack");
#define sigaltstack watch_sigaltstack
#endif

static int blocked(int sig) {
  sigset_t s;

  sigprocmask(SIG_BLOCK, 0, &s);
  return sigismember(&s, sig);
}

static void unblock_all(void) {
  sigset_t s;

  sigemptyset(&s);
  sigprocmask(SIG_SETMASK, &s, 0);
}

static void set(int sig, void (*h)(int), int flags, sigset_t* mask) {
  struct sigaction sa;

  memset(&sa, 0, sizeof sa);
  sa.sa_handler = h;
  sa.sa_flags = flags;
  if (mask)
    sa.sa_mask = *mask;
  sigaction(sig, &sa, 0);
}

static void set_info(int sig, void (*h)(int, siginfo_t*, void*), int flags) {
  struct sigaction sa;

  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = h;
  sa.sa_flags = flags | SA_SIGINFO;
  sigaction(sig, &sa, 0);
}

/* ---- the flags and the mask that sigaction keeps ---- */
static void on_any(int sig) {
  (void)sig;
}

static void flags(void) {
  struct sigaction sa, old;
  int all = SA_ONSTACK | SA_RESTART | SA_RESETHAND | SA_NOCLDSTOP | SA_NODEFER | SA_NOCLDWAIT | SA_SIGINFO;

  memset(&sa, 0, sizeof sa);
  sa.sa_handler = on_any;
  sa.sa_flags = all;
  sigemptyset(&sa.sa_mask);
  sigaddset(&sa.sa_mask, SIGKILL);
  sigaddset(&sa.sa_mask, SIGSTOP);
  sigaddset(&sa.sa_mask, SIGHUP);
  sigaction(SIGUSR1, &sa, 0);
  sigaction(SIGUSR1, 0, &old);
  printf("flags USR1 0x%x, mask 0x%x\n", old.sa_flags, (unsigned)old.sa_mask);
  sigaction(SIGCHLD, &sa, 0);
  sigaction(SIGCHLD, 0, &old);
  printf("flags CHLD 0x%x\n", old.sa_flags);
  sa.sa_handler = SIG_DFL;
  sigaction(SIGCHLD, &sa, 0);
  sigaction(SIGCHLD, 0, &old);
  printf("flags CHLD SIG_DFL 0x%x\n", old.sa_flags);
  sa.sa_flags = 0;
  sigaction(SIGCHLD, &sa, 0);
  sa.sa_handler = SIG_DFL;
  sigaction(SIGUSR1, &sa, 0);

  /* Unknown flag bits. */
  sa.sa_handler = on_any;
  sa.sa_flags = 0x7fff0000;
  errno = 0;
  int r = sigaction(SIGUSR2, &sa, 0);
  sigaction(SIGUSR2, 0, &old);
  printf("flags unknown: %d errno %d, kept 0x%x\n", r, r ? errno : 0, old.sa_flags);
  sa.sa_handler = SIG_DFL;
  sa.sa_flags = 0;
  sigaction(SIGUSR2, &sa, 0);
}

/* ---- the mask while a handler runs ---- */
static volatile int b_self, b_hup, b_usr2;
static void on_mask(int sig) {
  b_self = blocked(sig);
  b_hup = blocked(SIGHUP);
  b_usr2 = blocked(SIGUSR2);
}

static void masks(void) {
  sigset_t m, s;

  sigemptyset(&m);
  sigaddset(&m, SIGHUP);
  set(SIGUSR1, on_mask, 0, &m);
  raise(SIGUSR1);
  printf("handler mask: self %d, sa_mask HUP %d, other %d; after: self %d HUP %d\n", b_self, b_hup, b_usr2,
         blocked(SIGUSR1), blocked(SIGHUP));
  set(SIGUSR1, on_mask, SA_NODEFER, &m);
  raise(SIGUSR1);
  printf("SA_NODEFER: self %d, sa_mask HUP %d\n", b_self, b_hup);
  set(SIGUSR1, on_mask, SA_RESETHAND, 0);
  raise(SIGUSR1);
  struct sigaction old;
  sigaction(SIGUSR1, 0, &old);
  printf("SA_RESETHAND: self %d, then %s, flags 0x%x\n", b_self, old.sa_handler == SIG_DFL ? "SIG_DFL" : "handler",
         old.sa_flags);
  set_info(SIGUSR1, (void (*)(int, siginfo_t*, void*))on_mask, SA_RESETHAND);
  raise(SIGUSR1);
  sigaction(SIGUSR1, 0, &old);
  printf("SA_RESETHAND|SA_SIGINFO: self %d, then %s, flags 0x%x\n", b_self,
         old.sa_handler == SIG_DFL ? "SIG_DFL" : "handler", old.sa_flags);

  /* SIGKILL and SIGSTOP cannot be blocked. */
  sigfillset(&s);
  sigprocmask(SIG_SETMASK, &s, 0);
  sigprocmask(SIG_SETMASK, 0, &s);
  printf("full mask 0x%x\n", (unsigned)s);
  unblock_all();
}

/* ---- the order of several signals that become deliverable at once ---- */
static char seq[256];
static int seqn;
static void add(const char* t) {
  size_t n = strlen(t);

  if (seqn + n + 1 < sizeof seq) {
    memcpy(seq + seqn, t, n);
    seqn += (int)n;
    seq[seqn] = 0;
  }
}

static const char* name(int sig) {
  switch (sig) {
    case SIGHUP: return "HUP";
    case SIGINT: return "INT";
    case SIGALRM: return "ALRM";
    case SIGUSR1: return "USR1";
    case SIGUSR2: return "USR2";
    case SIGTERM: return "TERM";
    case SIGWINCH: return "WINCH";
    case SIGURG: return "URG";
    case SIGCHLD: return "CHLD";
    case SIGPIPE: return "PIPE";
    case SIGVTALRM: return "VTALRM";
    case SIGPROF: return "PROF";
  }
  return "?";
}

static volatile int depth;
static void on_order(int sig) {
  char b[64];

  depth++;
  snprintf(b, sizeof b, " %s(d%d,b%d%d%d%d)", name(sig), depth, blocked(SIGHUP), blocked(SIGINT), blocked(SIGUSR1),
           blocked(SIGUSR2));
  add(b);
  depth--;
}

static volatile int raised;
static void on_raise_other(int sig) {
  char b[32];

  snprintf(b, sizeof b, " <%s", name(sig));
  add(b);
  if (sig == SIGUSR1 && !raised++) {
    raise(SIGUSR2);
    raise(SIGUSR1);
  }
  snprintf(b, sizeof b, " %s>", name(sig));
  add(b);
}

static void order(void) {
  sigset_t s;

  set(SIGHUP, on_order, 0, 0);
  set(SIGINT, on_order, 0, 0);
  set(SIGUSR1, on_order, 0, 0);
  set(SIGUSR2, on_order, 0, 0);
  sigemptyset(&s);
  sigaddset(&s, SIGHUP);
  sigaddset(&s, SIGINT);
  sigaddset(&s, SIGUSR1);
  sigaddset(&s, SIGUSR2);
  sigprocmask(SIG_BLOCK, &s, 0);
  raise(SIGUSR2);
  raise(SIGHUP);
  raise(SIGUSR1);
  raise(SIGINT);
  raise(SIGUSR1); /* a second one of a pending signal is lost */
  seqn = 0;
  seq[0] = 0;
  unblock_all();
  printf("unblocked together:%s\n", seq);

  /* raise in a handler: another signal runs at once, its own signal after the handler. */
  set(SIGUSR1, on_raise_other, 0, 0);
  set(SIGUSR2, on_raise_other, 0, 0);
  seqn = 0;
  seq[0] = 0;
  raise(SIGUSR1);
  printf("raise in handler:%s\n", seq);
  set(SIGHUP, SIG_DFL, 0, 0);
  set(SIGINT, SIG_DFL, 0, 0);
  set(SIGUSR1, SIG_DFL, 0, 0);
  set(SIGUSR2, SIG_DFL, 0, 0);
}

/* ---- pending and ignored signals ---- */
static void pending(void) {
  sigset_t s, p;

  sigemptyset(&s);
  sigaddset(&s, SIGUSR1);
  sigaddset(&s, SIGCHLD);
  sigaddset(&s, SIGURG);
  sigaddset(&s, SIGWINCH);
  sigprocmask(SIG_BLOCK, &s, 0);
  set(SIGUSR1, SIG_IGN, 0, 0);
  raise(SIGUSR1); /* ignored: discarded although blocked? */
  raise(SIGCHLD); /* default action is to ignore it */
  raise(SIGURG);
  raise(SIGWINCH);
  sigpending(&p);
  printf("pending blocked: USR1 (SIG_IGN) %d, CHLD %d, URG %d, WINCH %d\n", sigismember(&p, SIGUSR1),
         sigismember(&p, SIGCHLD), sigismember(&p, SIGURG), sigismember(&p, SIGWINCH));
  set(SIGCHLD, SIG_IGN, 0, 0);
  sigpending(&p);
  printf("pending after SIG_IGN of CHLD: %d\n", sigismember(&p, SIGCHLD));
  set(SIGURG, SIG_DFL, 0, 0);
  sigpending(&p);
  printf("pending after SIG_DFL of URG: %d\n", sigismember(&p, SIGURG));
  set(SIGCHLD, SIG_DFL, 0, 0);
  set(SIGUSR1, SIG_DFL, 0, 0);
  unblock_all();
  sigpending(&p);
  printf("pending after unblock: 0x%x\n", (unsigned)p);
}

/* ---- sigwait ---- */
static volatile int handler_ran;
static void on_count(int sig) {
  (void)sig;
  handler_ran++;
}

static pthread_t main_thread;
static void* send_later(void* arg) {
  (void)arg;
  usleep(20000);
  pthread_kill(main_thread, SIGUSR2);
  return 0;
}

static void waits(void) {
  sigset_t s, p;
  int sig = 0, r;

  set(SIGUSR1, on_count, 0, 0);
  sigemptyset(&s);
  sigaddset(&s, SIGUSR1);
  sigprocmask(SIG_BLOCK, &s, 0);
  raise(SIGUSR1);
  r = sigwait(&s, &sig);
  sigpending(&p);
  printf("sigwait: %d sig %s, handler %d, pending %d\n", r, name(sig), handler_ran, sigismember(&p, SIGUSR1));

  /* A signal from another thread ends the wait. */
  sigaddset(&s, SIGUSR2);
  sigprocmask(SIG_BLOCK, &s, 0);
  main_thread = pthread_self();
  pthread_t t;
  pthread_create(&t, 0, send_later, 0);
  sig = 0;
  r = sigwait(&s, &sig);
  pthread_join(t, 0);
  printf("sigwait from thread: %d sig %s\n", r, name(sig));
  sigemptyset(&s);
  r = sigwait(0, &sig);
  printf("sigwait(NULL): %d\n", r);
  unblock_all();
  set(SIGUSR1, SIG_DFL, 0, 0);

  /* sigsuspend: the handler runs with the mask of the call (and its own signal); the old mask comes back. */
  sigemptyset(&s);
  sigaddset(&s, SIGUSR1);
  sigaddset(&s, SIGHUP);
  sigprocmask(SIG_BLOCK, &s, 0);
  set(SIGUSR1, on_mask, 0, 0);
  raise(SIGUSR1);
  sigemptyset(&s);
  sigaddset(&s, SIGUSR2);
  errno = 0;
  r = sigsuspend(&s);
  printf("sigsuspend: %d errno %d; in handler self %d HUP %d USR2 %d; after USR1 %d HUP %d USR2 %d\n", r, errno, b_self,
         b_hup, b_usr2, blocked(SIGUSR1), blocked(SIGHUP), blocked(SIGUSR2));
  unblock_all();
  set(SIGUSR1, SIG_DFL, 0, 0);

  printf("sigtimedwait %s, sigwaitinfo %s, sigqueue %s\n", dlsym(RTLD_DEFAULT, "sigtimedwait") ? "yes" : "no",
         dlsym(RTLD_DEFAULT, "sigwaitinfo") ? "yes" : "no", dlsym(RTLD_DEFAULT, "sigqueue") ? "yes" : "no");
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

/* ---- siginfo_t per source ---- */
static volatile int i_signo, i_code, i_pid, i_uid, i_errno, i_status;
static volatile uintptr_t i_addr;
static volatile int i_sival;
static volatile uintptr_t i_pc;
static void on_info(int sig, siginfo_t* si, void* uc) {
  (void)sig;
  i_pc = pc_of(uc);
  i_signo = si->si_signo;
  i_code = si->si_code;
  i_pid = si->si_pid;
  i_uid = si->si_uid;
  i_errno = si->si_errno;
  i_status = si->si_status;
  i_addr = (uintptr_t)si->si_addr;
  i_sival = si->si_value.sival_int;
}

static void print_info(const char* what) {
  printf("siginfo %s: signo %s code %d pid %s uid %s errno %d status %d addr %s value %d\n", what, name(i_signo),
         i_code, i_pid == getpid() ? "self" : i_pid == 0 ? "0" : "other",
         i_uid == (int)getuid() ? "self" : i_uid == 0 ? "0" : "other", i_errno, i_status,
         i_addr == i_pc ? "pc" : i_addr ? "other" : "0", i_sival);
}

static void infos(void) {
  set_info(SIGUSR1, on_info, 0);
  set_info(SIGALRM, on_info, 0);
  kill(getpid(), SIGUSR1);
  print_info("kill");
  raise(SIGUSR1);
  print_info("raise");
  pthread_kill(pthread_self(), SIGUSR1);
  print_info("pthread_kill");
  i_signo = 0;
  struct itimerval v;
  memset(&v, 0, sizeof v);
  v.it_value.tv_usec = 10000;
  setitimer(ITIMER_REAL, &v, 0);
  while (!i_signo)
    ;
  print_info("setitimer");
  set(SIGUSR1, SIG_DFL, 0, 0);
  set(SIGALRM, SIG_DFL, 0, 0);
}

/* ---- SIGPIPE and the timers of CPU time ---- */
static volatile int n_vt, n_prof;
static void on_cpu(int sig, siginfo_t* si, void* uc) {
  on_info(sig, si, uc);
  if (sig == SIGVTALRM)
    n_vt++;
  if (sig == SIGPROF)
    n_prof++;
}

static void cputimers(void) {
  struct itimerval v, o;
  int p[2];

  set_info(SIGPIPE, on_info, 0);
  pipe(p);
  close(p[0]);
  errno = 0;
  int r = (int)write(p[1], "x", 1);
  printf("write to a closed pipe: %d errno %d\n", r, errno);
  print_info("SIGPIPE");
  close(p[1]);
  set(SIGPIPE, SIG_DFL, 0, 0);

  set_info(SIGVTALRM, on_cpu, 0);
  set_info(SIGPROF, on_cpu, 0);
  memset(&v, 0, sizeof v);
  v.it_value.tv_usec = 20000;
  printf("ITIMER_VIRTUAL: %d\n", setitimer(ITIMER_VIRTUAL, &v, 0));
  getitimer(ITIMER_VIRTUAL, &o);
  printf("ITIMER_VIRTUAL running: %d\n", o.it_value.tv_sec || o.it_value.tv_usec);
  while (!n_vt)
    ;
  print_info("ITIMER_VIRTUAL");
  getitimer(ITIMER_VIRTUAL, &o);
  printf("ITIMER_VIRTUAL after it fired: %ld %d\n", (long)o.it_value.tv_sec, (int)o.it_value.tv_usec);
  v.it_interval.tv_usec = 10000;
  printf("ITIMER_PROF: %d\n", setitimer(ITIMER_PROF, &v, 0));
  while (n_prof < 3)
    ;
  memset(&v, 0, sizeof v);
  setitimer(ITIMER_PROF, &v, 0);
  print_info("ITIMER_PROF");
  errno = 0;
  printf("setitimer 3: %d errno %d\n", setitimer(3, &v, 0), errno);
  set(SIGVTALRM, SIG_DFL, 0, 0);
  set(SIGPROF, SIG_DFL, 0, 0);
}

/* ---- the ucontext_t of a handler ---- */
static void* alt_sp;
static volatile int u_ss_sp, u_ss_size, u_on_alt;
static volatile int u_onstack, u_link, u_mcsize_ok, u_mask_usr2, u_mask_self, u_ss_flags, u_sp_near;
static volatile uintptr_t marker_addr;

static uintptr_t sp_of(ucontext_t* uc) {
#if defined(__x86_64__)
  return uc->uc_mcontext->__ss.__rsp;
#elif defined(__i386__)
  return uc->uc_mcontext->__ss.__esp;
#elif defined(__arm64e__)
  return (uintptr_t)arm_thread_state64_get_sp(uc->uc_mcontext->__ss);
#elif defined(__arm64__) || defined(__aarch64__)
  return (uintptr_t)uc->uc_mcontext->__ss.__sp;
#else
  return uc->uc_mcontext->__ss.__sp;
#endif
}

static void on_context(int sig, siginfo_t* si, void* ucv) {
  ucontext_t* uc = ucv;

  (void)sig;
  (void)si;
  u_onstack = uc->uc_onstack;
  u_link = uc->uc_link != 0;
  u_mcsize_ok = uc->uc_mcsize >= sizeof(uc->uc_mcontext->__ss) && uc->uc_mcontext;
  u_mask_usr2 = sigismember(&uc->uc_sigmask, SIGUSR2);
  u_mask_self = sigismember(&uc->uc_sigmask, SIGUSR1);
  u_ss_flags = uc->uc_stack.ss_flags;
  u_ss_sp = uc->uc_stack.ss_sp == alt_sp ? 1 : uc->uc_stack.ss_sp ? 2 : 0;
  u_ss_size = (int)uc->uc_stack.ss_size;
  u_on_alt = (uintptr_t)&uc - (uintptr_t)alt_sp < SIGSTKSZ;
  /* The sp of the interrupted code: near a local of the function that raised the signal. */
  uintptr_t sp = sp_of(uc);
  u_sp_near = sp <= marker_addr + 4096 && sp + 4096 * 4 >= marker_addr;
}

static jmp_buf landing_jb;
static volatile int landed;
__attribute__((noinline)) static void landing(void) {
  landed++;
  longjmp(landing_jb, 1);
}

/* The handler moves the pc to landing(), with a stack pointer as after a call. */
static void on_redirect(int sig, siginfo_t* si, void* ucv) {
  ucontext_t* uc = ucv;
  uintptr_t f = (uintptr_t)landing;

  (void)sig;
  (void)si;
#if defined(__x86_64__)
  uc->uc_mcontext->__ss.__rip = f;
  uc->uc_mcontext->__ss.__rsp = ((uc->uc_mcontext->__ss.__rsp - 256) & ~(uintptr_t)15) - 8;
#elif defined(__i386__)
  uc->uc_mcontext->__ss.__eip = (unsigned)f;
  uc->uc_mcontext->__ss.__esp = (unsigned)(((uc->uc_mcontext->__ss.__esp - 256) & ~15u) - 4);
#elif defined(__arm64e__)
  arm_thread_state64_set_pc_fptr(uc->uc_mcontext->__ss, (void*)f);
  arm_thread_state64_set_sp(uc->uc_mcontext->__ss, (sp_of(uc) - 256) & ~(uintptr_t)15);
#elif defined(__arm64__) || defined(__aarch64__)
  uc->uc_mcontext->__ss.__pc = f;
  uc->uc_mcontext->__ss.__sp = (uc->uc_mcontext->__ss.__sp - 256) & ~(uint64_t)15;
#else
  uc->uc_mcontext->__ss.__pc = (unsigned)(f & ~(uintptr_t)1);
  uc->uc_mcontext->__ss.__cpsr = (uc->uc_mcontext->__ss.__cpsr & ~0x20u) | ((f & 1) ? 0x20u : 0);
  uc->uc_mcontext->__ss.__sp = (uc->uc_mcontext->__ss.__sp - 256) & ~7u;
#endif
}

static void contexts(void) {
  sigset_t s;

  {
    volatile char here = 0;
    marker_addr = (uintptr_t)&here;
    sigemptyset(&s);
    sigaddset(&s, SIGUSR2);
    sigprocmask(SIG_BLOCK, &s, 0);
    set_info(SIGUSR1, on_context, 0);
    raise(SIGUSR1);
    (void)here;
  }
  printf("ucontext: onstack %d link %d mcsize %d mask USR2 %d self %d ss_flags %d ss_sp %d ss_size %d sp %d\n",
         u_onstack, u_link, u_mcsize_ok, u_mask_usr2, u_mask_self, u_ss_flags, u_ss_sp, u_ss_size, u_sp_near);
  unblock_all();

  /* On the alternate stack. */
  stack_t ss, old;
  memset(&old, 0, sizeof old);
  sigaltstack(0, &old);
  printf("sigaltstack at start: flags %d size %d\n", old.ss_flags, (int)old.ss_size);
  ss.ss_sp = alt_sp = malloc(SIGSTKSZ);
  ss.ss_size = SIGSTKSZ;
  ss.ss_flags = 0;
  sigaltstack(&ss, 0);
  set_info(SIGUSR1, on_context, SA_ONSTACK);
  raise(SIGUSR1);
  printf("ucontext on the alternate stack: handler on it %d, onstack %d ss_flags %d ss_sp %d ss_size %s\n", u_on_alt,
         u_onstack, u_ss_flags, u_ss_sp, u_ss_size == SIGSTKSZ ? "SIGSTKSZ" : u_ss_size ? "other" : "0");
  stack_t in;
  sigaltstack(0, &in);
  printf("sigaltstack after the handler: flags %d\n", in.ss_flags);
  ss.ss_flags = SS_DISABLE;
  printf("disable: %d\n", sigaltstack(&ss, 0));
  sigaltstack(0, &old);
  printf("sigaltstack after disable: flags %d\n", old.ss_flags);
  ss.ss_flags = SS_ONSTACK;
  errno = 0;
  printf("SS_ONSTACK as flag: %d errno %d\n", sigaltstack(&ss, 0), errno);

  /* Return to another pc. */
  set_info(SIGUSR1, on_redirect, 0);
  if (!setjmp(landing_jb)) {
    raise(SIGUSR1);
    printf("redirect: not taken\n");
  }
  printf("redirect: landed %d, USR1 blocked %d\n", landed, blocked(SIGUSR1));
  unblock_all();
  set(SIGUSR1, SIG_DFL, 0, 0);
}

/* ---- errors ---- */
static void errors(void) {
  struct sigaction sa;
  int r;

  memset(&sa, 0, sizeof sa);
  sa.sa_handler = SIG_DFL;
  errno = 0;
  r = sigaction(SIGKILL, &sa, 0);
  printf("sigaction KILL SIG_DFL: %d errno %d\n", r, r ? errno : 0);
  sa.sa_handler = SIG_IGN;
  errno = 0;
  r = sigaction(SIGSTOP, &sa, 0);
  printf("sigaction STOP SIG_IGN: %d errno %d\n", r, r ? errno : 0);
  errno = 0;
  r = sigaction(SIGKILL, 0, &sa);
  printf("sigaction KILL query: %d errno %d\n", r, r ? errno : 0);
  errno = 0;
  r = sigaction(32, 0, &sa);
  printf("sigaction 32 query: %d errno %d\n", r, r ? errno : 0);
  errno = 0;
  r = signal(SIGKILL, on_any) == SIG_ERR;
  printf("signal KILL: SIG_ERR %d errno %d\n", r, errno);
  errno = 0;
  r = kill(getpid(), 0);
  printf("kill self 0: %d\n", r);
  errno = 0;
  r = kill(99999999, 0);
  printf("kill no such pid: %d errno %d\n", r, errno);
  errno = 0;
  r = kill(getpid(), 32);
  printf("kill 32: %d errno %d\n", r, errno);
  errno = 0;
  r = kill(getpid(), -1);
  printf("kill -1: %d errno %d\n", r, errno);
  r = pthread_kill(pthread_self(), 0);
  printf("pthread_kill 0: %d\n", r);
  r = pthread_kill(pthread_self(), 32);
  printf("pthread_kill 32: %d\n", r);
  errno = 0;
  r = sigprocmask(SIG_BLOCK + 10, 0, 0);
  printf("sigprocmask bad how, no set: %d errno %d\n", r, r ? errno : 0);
  r = pthread_sigmask(99, 0, 0);
  printf("pthread_sigmask bad how, no set: %d\n", r);
}

int main(int argc, char** argv) {
  const char* only = argc > 1 && strcmp(argv[1], "arg1") ? argv[1] : "";

  setvbuf(stdout, 0, _IONBF, 0);
  if (!*only || !strcmp(only, "flags"))
    flags();
  if (!*only || !strcmp(only, "masks"))
    masks();
  if (!*only || !strcmp(only, "order"))
    order();
  if (!*only || !strcmp(only, "pending"))
    pending();
  if (!*only || !strcmp(only, "waits"))
    waits();
  if (!*only || !strcmp(only, "infos"))
    infos();
  if (!*only || !strcmp(only, "cputimers"))
    cputimers();
  if (!*only || !strcmp(only, "contexts"))
    contexts();
  if (!*only || !strcmp(only, "errors"))
    errors();
  printf("done\n");
  return 0;
}
