/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Signals. The loader keeps the actions, masks, pending signals and the timer (src/loader/signals/signals.cpp)
   and delivers a signal through mrun_sigtramp (syscalls/sys*.S), which calls the handler and then sigreturn.
   The system calls return 0 or a result, or -errno. */
#include <errno.h>
#include <signal.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

extern int mrun_sigaction(int sig, const struct sigaction* act, struct sigaction* old, void (*tramp)(void));
extern int mrun_sigprocmask(int how, const sigset_t* set, sigset_t* old);
extern int mrun_sigpending(sigset_t* set);
extern int mrun_sigaltstack(const stack_t* ss, stack_t* old);
extern int mrun_setitimer(int which, const struct itimerval* v, struct itimerval* old);
extern int mrun_getitimer(int which, struct itimerval* v);
extern int mrun_sigsuspend(sigset_t mask);
extern int mrun_sigwait(sigset_t set);
extern int mrun_kill(int pid, int sig);
extern int mrun_pthread_kill(unsigned long thread, int sig);
extern void mrun_sigtramp(void);
extern void mrun_tyield(void);
extern unsigned long mrun_tself(void);

static int result(int r) {
  if (r < 0) {
    errno = -r;
    return -1;
  }

  return r;
}

int sigaction(int sig, const struct sigaction* act, struct sigaction* old) {
  return result(mrun_sigaction(sig, act, old, mrun_sigtramp));
}

/* Interrupted system calls are restarted unless siginterrupt asked otherwise, as in Darwin's signal(). */
static sigset_t interrupting;

void (*signal(int sig, void (*h)(int)))(int) {
  struct sigaction a, old;

  memset(&a, 0, sizeof a);
  a.sa_handler = h;

  if (sig > 0 && sig < NSIG && !(interrupting & (1u << (sig - 1))))
    a.sa_flags = SA_RESTART;
  if (sigaction(sig, &a, &old) < 0)
    return SIG_ERR;
  return old.sa_handler;
}

int siginterrupt(int sig, int flag) {
  struct sigaction a;

  if (sigaction(sig, 0, &a) < 0)
    return -1;
  if (flag) {
    interrupting |= 1u << (sig - 1);
    a.sa_flags &= ~SA_RESTART;
  } else {
    interrupting &= ~(1u << (sig - 1));
    a.sa_flags |= SA_RESTART;
  }

  return sigaction(sig, &a, 0);
}

int sigprocmask(int how, const sigset_t* set, sigset_t* old) {
  return result(mrun_sigprocmask(how, set, old));
}

int pthread_sigmask(int how, const sigset_t* set, sigset_t* old) {
  int r = mrun_sigprocmask(how, set, old);

  return r < 0 ? -r : 0;
}

int sigpending(sigset_t* set) {
  return result(mrun_sigpending(set));
}

int sigaltstack(const stack_t* ss, stack_t* old) {
  return result(mrun_sigaltstack(ss, old));
}

int kill(pid_t pid, int sig) {
  return result(mrun_kill(pid, sig));
}

int raise(int sig) {
  return result(mrun_pthread_kill(mrun_tself(), sig));
}

int killpg(pid_t pgrp, int sig) {
  return kill(-pgrp, sig);
}

int setitimer(int which, const struct itimerval* v, struct itimerval* old) {
  return result(mrun_setitimer(which, v, old));
}

int getitimer(int which, struct itimerval* v) {
  return result(mrun_getitimer(which, v));
}

unsigned alarm(unsigned seconds) {
  struct itimerval v, old;

  memset(&v, 0, sizeof v);
  v.it_value.tv_sec = seconds;
  if (setitimer(ITIMER_REAL, &v, &old) < 0)
    return 0;
  return old.it_value.tv_sec + (old.it_value.tv_usec >= 500000);
}

useconds_t ualarm(useconds_t us, useconds_t interval) {
  struct itimerval v, old;

  v.it_value.tv_sec = us / 1000000;
  v.it_value.tv_usec = us % 1000000;
  v.it_interval.tv_sec = interval / 1000000;
  v.it_interval.tv_usec = interval % 1000000;
  if (setitimer(ITIMER_REAL, &v, &old) < 0)
    return 0;
  return old.it_value.tv_sec * 1000000 + old.it_value.tv_usec;
}

/* The loader answers 1 while no signal has arrived: other threads may run and send one. */
int sigsuspend(const sigset_t* mask) {
  int r;

  while ((r = mrun_sigsuspend(*mask)) == 1)
    mrun_tyield();
  return result(r);
}

/* The loader answers 0 while no signal of SET is pending. */
int sigwait(const sigset_t* set, int* sig) {
  int r;

  if (!set)
    return EINVAL;
  while ((r = mrun_sigwait(*set)) == 0)
    mrun_tyield();
  if (r < 0)
    return -r;
  *sig = r;
  return 0;
}

int pause(void) {
  sigset_t m;

  mrun_sigprocmask(SIG_BLOCK, 0, &m);
  return sigsuspend(&m);
}

/* The set functions: <signal.h> may define them as macros. */
#undef sigemptyset
#undef sigfillset
#undef sigaddset
#undef sigdelset
#undef sigismember

int sigemptyset(sigset_t* s) {
  *s = 0;
  return 0;
}

int sigfillset(sigset_t* s) {
  *s = ~(sigset_t)0;
  return 0;
}

int sigaddset(sigset_t* s, int sig) {
  if (sig <= 0 || sig >= NSIG) {
    errno = EINVAL;
    return -1;
  }

  *s |= 1u << (sig - 1);
  return 0;
}

int sigdelset(sigset_t* s, int sig) {
  if (sig <= 0 || sig >= NSIG) {
    errno = EINVAL;
    return -1;
  }

  *s &= ~(1u << (sig - 1));
  return 0;
}

int sigismember(const sigset_t* s, int sig) {
  if (sig <= 0 || sig >= NSIG) {
    errno = EINVAL;
    return -1;
  }

  return (*s >> (sig - 1)) & 1;
}

/* abort(): a handler of SIGABRT runs first; when it returns, or without one, the loader ends the program by SIGABRT. */
void mrun_abort_signal(void) {
  struct sigaction a;

  if (mrun_sigaction(SIGABRT, 0, &a, 0) == 0 && a.sa_handler != SIG_DFL && a.sa_handler != SIG_IGN) {
    sigset_t s = 1u << (SIGABRT - 1);

    mrun_sigprocmask(SIG_UNBLOCK, &s, 0);
    mrun_pthread_kill(mrun_tself(), SIGABRT);
  }
}
