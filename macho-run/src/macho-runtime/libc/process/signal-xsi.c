/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The XSI signal functions of System V (sigset, sighold, sigrelse, sigignore, sigpause) and psignal. */
#include <errno.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>

static int one(int sig, sigset_t* set) {
  if (sig <= 0 || sig >= NSIG) {
    errno = EINVAL;
    return -1;
  }

  *set = 1u << (sig - 1);
  return 0;
}

int sighold(int sig) {
  sigset_t set;

  return one(sig, &set) ? -1 : sigprocmask(SIG_BLOCK, &set, NULL);
}

int sigrelse(int sig) {
  sigset_t set;

  return one(sig, &set) ? -1 : sigprocmask(SIG_UNBLOCK, &set, NULL);
}

int sigignore(int sig) {
  struct sigaction a;

  memset(&a, 0, sizeof a);
  a.sa_handler = SIG_IGN;
  return sigaction(sig, &a, NULL);
}

/* Returns SIG_HOLD when SIG was blocked, else the action before. */
void (*sigset(int sig, void (*handler)(int)))(int) {
  sigset_t set, mask;
  struct sigaction a, old;

  if (one(sig, &set))
    return SIG_ERR;

  if (handler == SIG_HOLD) {
    if (sigaction(sig, NULL, &old) || sigprocmask(SIG_BLOCK, &set, &mask))
      return SIG_ERR;
  } else {
    memset(&a, 0, sizeof a);
    a.sa_handler = handler;
    if (sigaction(sig, &a, &old) || sigprocmask(SIG_UNBLOCK, &set, &mask))
      return SIG_ERR;
  }

  return mask & set ? SIG_HOLD : old.sa_handler;
}

/* The X/Open sigpause: waits with SIG removed from the mask. */
int sigpause(int sig) {
  sigset_t set, mask;

  if (one(sig, &set) || sigprocmask(SIG_BLOCK, NULL, &mask))
    return -1;
  mask &= ~set;
  return sigsuspend(&mask);
}

/* The BSD calls with the mask in an int. Both return the mask of before. */
int sigblock(int mask) {
  sigset_t set = (sigset_t)mask, old = 0;

  return sigprocmask(SIG_BLOCK, &set, &old) ? -1 : (int)old;
}

int sigsetmask(int mask) {
  sigset_t set = (sigset_t)mask, old = 0;

  return sigprocmask(SIG_SETMASK, &set, &old) ? -1 : (int)old;
}

/* Old SDKs declare the signal number as unsigned. */
void mrun_psignal(int sig, const char* s) __asm("_psignal");

void mrun_psignal(int sig, const char* s) {
  const char* c = sig >= 0 && sig < NSIG ? sys_siglist[sig] : "Unknown signal";

  if (s && *s) {
    write(STDERR_FILENO, s, strlen(s));
    write(STDERR_FILENO, ": ", 2);
  }

  write(STDERR_FILENO, c, strlen(c));
  write(STDERR_FILENO, "\n", 1);
}
