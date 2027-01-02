/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* System V semaphores, shared memory and message queues. The objects are those of the host; the loader
   (syscalls/ipc/system-v.cpp) translates, and the structures of Darwin are filled here. */
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include "mrunipc.h"

extern long mrun_sysvipc(long op, const uint64_t* args);

#define ARG(x) ((uint64_t)(int64_t)(x))
#define PTR(x) ((uint64_t)(uintptr_t)(x))

static long ipc(long op, const uint64_t* a) {
  long r = mrun_sysvipc(op, a);

  if (r < 0 && r > -4096) { /* shmat returns an address */
    errno = (int)-r;
    return -1;
  }

  return r;
}

key_t ftok(const char* path, int id) {
  struct stat st;

  if (stat(path, &st) != 0)
    return (key_t)-1;

  return (key_t)(((uint32_t)(id & 0xff) << 24) | ((uint32_t)(st.st_dev & 0xff) << 16) | (uint32_t)(st.st_ino & 0xffff));
}

static void fill_perm(struct __ipc_perm_new* p, const uint64_t* s) {
  p->uid = (uid_t)s[IPC_MRUN_UID];
  p->gid = (gid_t)s[IPC_MRUN_GID];
  p->cuid = (uid_t)s[IPC_MRUN_CUID];
  p->cgid = (gid_t)s[IPC_MRUN_CGID];
  p->mode = (mode_t)s[IPC_MRUN_MODE];
}

static void take_perm(const struct __ipc_perm_new* p, uint64_t* s) {
  s[IPC_MRUN_UID] = p->uid;
  s[IPC_MRUN_GID] = p->gid;
  s[IPC_MRUN_MODE] = p->mode;
}

int semget(key_t key, int nsems, int flags) {
  uint64_t a[8] = {ARG(key), ARG(nsems), ARG(flags)};
  return (int)ipc(IPC_MRUN_SEMGET, a);
}

int semop(int id, struct sembuf* ops, size_t n) {
  uint64_t a[8] = {ARG(id), PTR(ops), n};
  return (int)ipc(IPC_MRUN_SEMOP, a);
}

int semctl(int id, int num, int cmd, ...) {
  union semun arg;
  uint64_t s[IPC_MRUN_WORDS] = {0};
  uint64_t a[8] = {ARG(id), ARG(num), ARG(cmd)};
  int r;

  arg.val = 0;

  if (cmd == SETVAL || cmd == GETALL || cmd == SETALL || cmd == IPC_STAT || cmd == IPC_SET) {
    va_list ap;
    va_start(ap, cmd);
    arg = va_arg(ap, union semun);
    va_end(ap);
  }

  if (cmd == SETVAL)
    a[3] = ARG(arg.val);
  else if (cmd == GETALL || cmd == SETALL)
    a[3] = PTR(arg.array);
  else if (cmd == IPC_STAT || cmd == IPC_SET) {
    if (!arg.buf) {
      errno = EFAULT;
      return -1;
    }

    if (cmd == IPC_SET)
      take_perm(&arg.buf->sem_perm, s);
    a[3] = PTR(s);
  }

  r = (int)ipc(IPC_MRUN_SEMCTL, a);

  if (r == 0 && cmd == IPC_STAT) {
    memset(arg.buf, 0, sizeof *arg.buf);
    fill_perm(&arg.buf->sem_perm, s);
    arg.buf->sem_nsems = (unsigned short)s[IPC_MRUN_COUNT];
    arg.buf->sem_otime = (time_t)s[IPC_MRUN_OTIME];
    arg.buf->sem_ctime = (time_t)s[IPC_MRUN_CTIME];
  }

  return r;
}

int shmget(key_t key, size_t size, int flags) {
  uint64_t a[8] = {ARG(key), size, ARG(flags)};
  return (int)ipc(IPC_MRUN_SHMGET, a);
}

void* shmat(int id, const void* addr, int flags) {
  uint64_t a[8] = {ARG(id), PTR(addr), ARG(flags)};
  return (void*)(uintptr_t)ipc(IPC_MRUN_SHMAT, a);
}

int shmdt(const void* addr) {
  uint64_t a[8] = {PTR(addr)};
  return (int)ipc(IPC_MRUN_SHMDT, a);
}

int shmctl(int id, int cmd, struct shmid_ds* buf) {
  uint64_t s[IPC_MRUN_WORDS] = {0};
  uint64_t a[8] = {ARG(id), ARG(cmd), PTR(s)};
  int r;

  if ((cmd == IPC_STAT || cmd == IPC_SET) && !buf) {
    errno = EFAULT;
    return -1;
  }

  if (cmd == IPC_SET)
    take_perm(&buf->shm_perm, s);

  r = (int)ipc(IPC_MRUN_SHMCTL, a);

  if (r == 0 && cmd == IPC_STAT) {
    memset(buf, 0, sizeof *buf);
    fill_perm(&buf->shm_perm, s);
    buf->shm_segsz = (size_t)s[IPC_MRUN_COUNT];
    buf->shm_lpid = (pid_t)s[IPC_MRUN_LPID];
    buf->shm_cpid = (pid_t)s[IPC_MRUN_CPID];
    buf->shm_nattch = (shmatt_t)s[IPC_MRUN_NATTCH];
    buf->shm_atime = (time_t)s[IPC_MRUN_OTIME];
    buf->shm_dtime = (time_t)s[IPC_MRUN_RTIME];
    buf->shm_ctime = (time_t)s[IPC_MRUN_CTIME];
  }

  return r;
}

int msgget(key_t key, int flags) {
  uint64_t a[8] = {ARG(key), ARG(flags)};
  return (int)ipc(IPC_MRUN_MSGGET, a);
}

/* A message is a long type followed by the text: the loader gets the two apart. */
int msgsnd(int id, const void* msg, size_t size, int flags) {
  uint64_t a[8] = {ARG(id), 0, size, ARG(flags), 0};

  if (!msg) {
    errno = EFAULT;
    return -1;
  }

  a[1] = PTR((const char*)msg + sizeof(long));
  a[4] = ARG(*(const long*)msg);
  return (int)ipc(IPC_MRUN_MSGSND, a);
}

ssize_t msgrcv(int id, void* msg, size_t size, long type, int flags) {
  int64_t mtype = 0;
  uint64_t a[8] = {ARG(id), 0, size, ARG(flags), ARG(type), PTR(&mtype)};
  ssize_t r;

  if (!msg) {
    errno = EFAULT;
    return -1;
  }

  a[1] = PTR((char*)msg + sizeof(long));
  r = (ssize_t)ipc(IPC_MRUN_MSGRCV, a);

  if (r >= 0)
    *(long*)msg = (long)mtype;
  return r;
}

int msgctl(int id, int cmd, struct msqid_ds* buf) {
  uint64_t s[IPC_MRUN_WORDS] = {0};
  uint64_t a[8] = {ARG(id), ARG(cmd), PTR(s)};
  int r;

  if ((cmd == IPC_STAT || cmd == IPC_SET) && !buf) {
    errno = EFAULT;
    return -1;
  }

  if (cmd == IPC_SET) {
    take_perm(&buf->msg_perm, s);
    s[IPC_MRUN_QBYTES] = buf->msg_qbytes;
  }

  r = (int)ipc(IPC_MRUN_MSGCTL, a);

  if (r == 0 && cmd == IPC_STAT) {
    memset(buf, 0, sizeof *buf);
    fill_perm(&buf->msg_perm, s);
    buf->msg_cbytes = s[IPC_MRUN_CBYTES];
    buf->msg_qnum = s[IPC_MRUN_COUNT];
    buf->msg_qbytes = s[IPC_MRUN_QBYTES];
    buf->msg_lspid = (pid_t)s[IPC_MRUN_LPID];
    buf->msg_lrpid = (pid_t)s[IPC_MRUN_CPID];
    buf->msg_stime = (time_t)s[IPC_MRUN_OTIME];
    buf->msg_rtime = (time_t)s[IPC_MRUN_RTIME];
    buf->msg_ctime = (time_t)s[IPC_MRUN_CTIME];
  }

  return r;
}
