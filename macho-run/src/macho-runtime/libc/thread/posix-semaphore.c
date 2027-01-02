/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* POSIX semaphores as on Darwin: named ones only (sem_open), which the loader keeps as named semaphores of the host
   (src/loader/syscalls/ipc/semaphores.cpp), so that other processes share them. sem_init, sem_getvalue and sem_destroy
   fail with ENOSYS, as on macOS. A sem_t* is an entry of `slots`, which holds the loader's number plus one; another
   pointer, or one that sem_close has closed, is EBADF. */
#include <mrun-fork.h>
#include <errno.h>
#include <stdarg.h>
#include <stddef.h>

typedef int sem_t;

extern long mrun_sem_open(const char* name, long oflag, long mode, long value);
extern long mrun_sem(long op, long arg);
extern void mrun_lock(volatile int*);
extern void mrun_unlock(volatile int*);

enum { SEM_CLOSE = 0, SEM_POST = 1, SEM_TRYWAIT = 2, SEM_WAIT = 3, SEM_UNLINK = 4 };
#define SEM_RETRY 0x4000 /* the thread has waited a while: call again */
#define NSLOTS 4096
#define O_CREAT_ 0x200

static sem_t slots[NSLOTS];
static volatile int slot_lock;
MRUN_FORK_LOCK(slot_lock, MRUN_RANK_VALUE);

static int fail(long r) {
  errno = (int)-r;
  return -1;
}

static long number(sem_t* s) {
  if (s < slots || s >= slots + NSLOTS || ((char*)s - (char*)slots) % sizeof *s || !*s)
    return -1;
  return *s - 1;
}

sem_t* sem_open(const char* name, int oflag, ...) {
  long mode = 0, value = 0;

  if (oflag & O_CREAT_) {
    va_list ap;
    va_start(ap, oflag);
    mode = va_arg(ap, int);
    value = va_arg(ap, unsigned);
    va_end(ap);
  }

  long n = mrun_sem_open(name, oflag, mode, value);

  if (n < 0) {
    errno = (int)-n;
    return (sem_t*)-1; /* SEM_FAILED */
  }

  mrun_lock(&slot_lock);
  for (int i = 0; i < NSLOTS; i++)
    if (!slots[i]) {
      slots[i] = (sem_t)n + 1;
      mrun_unlock(&slot_lock);
      return &slots[i];
    }
  mrun_unlock(&slot_lock);
  mrun_sem(SEM_CLOSE, n);
  errno = EMFILE;
  return (sem_t*)-1;
}

int sem_close(sem_t* s) {
  mrun_lock(&slot_lock);
  long n = number(s);
  if (n >= 0)
    *s = 0;
  mrun_unlock(&slot_lock);
  if (n < 0)
    return fail(-EBADF);
  long r = mrun_sem(SEM_CLOSE, n);
  return r < 0 ? fail(r) : 0;
}

int sem_unlink(const char* name) {
  long r = mrun_sem(SEM_UNLINK, (long)name);
  return r < 0 ? fail(r) : 0;
}

static int op(sem_t* s, int what) {
  long n = number(s), r;

  if (n < 0)
    return fail(-EBADF);
  do
    r = mrun_sem(what, n);
  while (r == -SEM_RETRY);
  return r < 0 ? fail(r) : 0;
}

int sem_post(sem_t* s) {
  return op(s, SEM_POST);
}

int sem_trywait(sem_t* s) {
  return op(s, SEM_TRYWAIT);
}

int sem_wait(sem_t* s) {
  return op(s, SEM_WAIT);
}

int sem_init(sem_t* s, int shared, unsigned value) {
  (void)s;
  (void)shared;
  (void)value;
  return fail(-ENOSYS);
}

int sem_getvalue(sem_t* s, int* value) {
  (void)s;
  (void)value;
  return fail(-ENOSYS);
}

int sem_destroy(sem_t* s) {
  (void)s;
  return fail(-ENOSYS);
}

/* Darwin gives every policy the range of the priorities of normal threads. */
int sched_get_priority_min(int policy) {
  (void)policy;
  return 15;
}

int sched_get_priority_max(int policy) {
  (void)policy;
  return 47;
}
