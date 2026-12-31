/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

// The calls of SystemVIpc. With green threads a call that would block is tried
// without waiting first and then waits on another thread of the loader.
#include "core/machine.h"
#include "syscalls/blocking.h"
#include "syscalls/memory/address-space.h"
#include "syscalls/ipc/system-v.h"
#include "syscalls/memory/address-space.h"
#include <cerrno>
#include <cstring>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <unistd.h>
#include <vector>

#include "../../../macho-runtime/include/mrunipc.h"
#include "guest/darwin-errors.h"

namespace {
// <sys/ipc.h>, <sys/sem.h> and <sys/shm.h> of Darwin. IPC_CREAT, IPC_EXCL,
// IPC_NOWAIT, IPC_RMID, IPC_SET, IPC_STAT, SEM_UNDO, MSG_NOERROR, SHM_RDONLY
// and SHM_RND have the same values on Linux.
enum {
  D_GETNCNT = 3,
  D_GETPID = 4,
  D_GETVAL = 5,
  D_GETALL = 6,
  D_GETZCNT = 7,
  D_SETVAL = 8,
  D_SETALL = 9
};
const size_t MaxMessage = 1 << 20; // above the msgmax of any host

// The headers of macOS and OpenBSD declare it.
#if !defined(__APPLE__) && !defined(__OpenBSD__)
union semun {
  int val;
  semid_ds *buf;
  unsigned short *array;
};
#endif

int ipcError(int error) {
#ifndef __APPLE__
  if (error == EIDRM)
    return darwin::IDENTIFIER_REMOVED;

  if (error == ENOMSG)
    return darwin::NO_MESSAGE;
#endif
  return processError(error);
}

int64_t result(long r) { return r < 0 ? -ipcError(errno) : r; }

void statPerm(const ipc_perm &p, uint64_t *s) {
  s[IPC_MRUN_UID] = p.uid;
  s[IPC_MRUN_GID] = p.gid;
  s[IPC_MRUN_CUID] = p.cuid;
  s[IPC_MRUN_CGID] = p.cgid;
  s[IPC_MRUN_MODE] = p.mode & 0777;
}

void setPerm(const uint64_t *s, ipc_perm &p) {
  p.uid = (uid_t)s[IPC_MRUN_UID];
  p.gid = (gid_t)s[IPC_MRUN_GID];
  p.mode = s[IPC_MRUN_MODE] & 0777;
}
} // namespace

template <class Call>
void SystemVIpc::blocking(int flags, int64_t &r, Call call) {
  if (flags & IPC_NOWAIT) {
    r = call(flags);
  } else if (int64_t g = blockingCall(
                 machine, false, r, [&] { return call(flags); },
                 [&] { return call(flags | IPC_NOWAIT); })) {
    r = g;
  }
}

// semget(key, nsems, flags)
int64_t SystemVIpc::semGet(const Args &a) {
  return result(semget((key_t)a[0], (int)a[1], (int)a[2]));
}

// semop(id, sops, nsops): struct sembuf is the same
int64_t SystemVIpc::semOp(const Args &a) {
  Memory &m = machine.mem();
  const int id = (int)a[0];
  if (a[2] == 0 || a[2] > 4096)
    return a[2] ? -darwin::ARGUMENT_LIST_TOO_LONG : -darwin::INVALID_ARGUMENT;

  std::vector<sembuf> ops(a[2]);

  if (!m.read(a[1], ops.data(), ops.size() * sizeof(sembuf)))
    return -darwin::BAD_ADDRESS;

  // IPC_NOWAIT is a flag of each operation.
  bool nowait = false;

  for (auto &o : ops)
    nowait |= (o.sem_flg & IPC_NOWAIT) != 0;

  int64_t r;

  blocking(nowait ? IPC_NOWAIT : 0, r, [&](int flags) {
    std::vector<sembuf> v = ops;

    for (auto &o : v)
      o.sem_flg |= flags & IPC_NOWAIT;

    return result(semop(id, v.data(), v.size()));
  });
  return r;
}

// semctl(id, semnum, cmd, value, array or status)
int64_t SystemVIpc::semControl(const Args &a) {
  const int id = (int)a[0];
  const int num = (int)a[1], cmd = (int)a[2];
  semun u;
  u.val = 0;

  if (cmd == IPC_RMID)
    return result(semctl(id, 0, IPC_RMID, u));

  if (cmd == D_GETPID || cmd == D_GETVAL || cmd == D_GETNCNT ||
      cmd == D_GETZCNT) {
    int host = cmd == D_GETPID    ? GETPID
               : cmd == D_GETVAL  ? GETVAL
               : cmd == D_GETNCNT ? GETNCNT
                                  : GETZCNT;
    return result(semctl(id, num, host, u));
  }

  if (cmd == D_SETVAL) {
    u.val = (int)a[3];
    return result(semctl(id, num, SETVAL, u));
  }

  if (cmd != IPC_STAT && cmd != IPC_SET && cmd != D_GETALL && cmd != D_SETALL)
    return -darwin::INVALID_ARGUMENT;

  return semStatus(a);
}

int64_t SystemVIpc::semStatus(const Args &a) {
  Memory &m = machine.mem();
  const int id = (int)a[0];
  const int cmd = (int)a[2];
  uint64_t st[IPC_MRUN_WORDS] = {0};
  semun u;
  u.val = 0;
  semid_ds ds;
  u.buf = &ds;

  if (cmd == IPC_SET) {
    if (!m.read(a[3], st, sizeof st) || semctl(id, 0, IPC_STAT, u) < 0)
      return result(-1);

    setPerm(st, ds.sem_perm);
    return result(semctl(id, 0, IPC_SET, u));
  }

  // IPC_STAT, and the number of semaphores for GETALL and SETALL.
  if (semctl(id, 0, IPC_STAT, u) < 0)
    return result(-1);

  if (cmd == IPC_STAT) {
    statPerm(ds.sem_perm, st);
    st[IPC_MRUN_COUNT] = ds.sem_nsems;
    st[IPC_MRUN_OTIME] = ds.sem_otime;
    st[IPC_MRUN_CTIME] = ds.sem_ctime;
    return m.store(a[3], st, sizeof st) ? 0 : -darwin::BAD_ADDRESS;
  }

  std::vector<unsigned short> values(ds.sem_nsems);
  u.array = values.data();

  if (cmd == D_SETALL) {
    if (!m.read(a[3], values.data(), values.size() * 2))
      return -darwin::BAD_ADDRESS;

    return result(semctl(id, 0, SETALL, u));
  }

  int r = semctl(id, 0, GETALL, u);
  return r < 0 ? result(r)
         : m.store(a[3], values.data(), values.size() * 2)
             ? 0
             : -darwin::BAD_ADDRESS;
}

// shmget(key, size, flags)
int64_t SystemVIpc::shmGet(const Args &a) {
  return result(shmget((key_t)a[0], (size_t)a[1], (int)a[2]));
}

// shmat(id, addr, flags)
int64_t SystemVIpc::shmAttach(const Args &a) {
  const int id = (int)a[0];
  shmid_ds ds;

  if (shmctl(id, IPC_STAT, &ds) < 0)
    return -ipcError(errno);

  return space.attachShm(id, a[1], (int)a[2], ds.shm_segsz);
}

// shmctl(id, cmd, status)
int64_t SystemVIpc::shmControl(const Args &a) {
  Memory &m = machine.mem();
  const int id = (int)a[0];
  uint64_t st[IPC_MRUN_WORDS] = {0};
  const int cmd = (int)a[1];
  shmid_ds ds;

  if (cmd == IPC_RMID)
    return result(shmctl(id, IPC_RMID, nullptr));

  if (cmd != IPC_STAT && cmd != IPC_SET)
    return -darwin::INVALID_ARGUMENT;

  if (shmctl(id, IPC_STAT, &ds) < 0)
    return result(-1);

  if (cmd == IPC_SET) {
    if (!m.read(a[2], st, sizeof st))
      return -darwin::BAD_ADDRESS;

    setPerm(st, ds.shm_perm);
    return result(shmctl(id, IPC_SET, &ds));
  }

  statPerm(ds.shm_perm, st);
  st[IPC_MRUN_COUNT] = ds.shm_segsz;
  st[IPC_MRUN_LPID] = ds.shm_lpid;
  st[IPC_MRUN_CPID] = ds.shm_cpid;
  // The native runner attaches a segment twice (in this process and in the
  // helper): count it once.
  const uint64_t own =
      machine.options().native ? space.attachmentsOfShm(id) : 0;
  st[IPC_MRUN_NATTCH] = ds.shm_nattch - std::min<uint64_t>(own, ds.shm_nattch);
  st[IPC_MRUN_OTIME] = ds.shm_atime;
  st[IPC_MRUN_RTIME] = ds.shm_dtime;
  st[IPC_MRUN_CTIME] = ds.shm_ctime;
  return m.store(a[2], st, sizeof st) ? 0 : -darwin::BAD_ADDRESS;
}

// msgget(key, flags)
int64_t SystemVIpc::msgGet(const Args &a) {
  return result(msgget((key_t)a[0], (int)a[1]));
}

// msgsnd(id, text, size, flags, type): a message of the host is its long and
// the text
int64_t SystemVIpc::msgSend(const Args &a) {
  Memory &m = machine.mem();
  const int id = (int)a[0];
  const size_t n = a[2];

  if (n > MaxMessage)
    return -darwin::INVALID_ARGUMENT;

  std::vector<long> msg(1 + (n + sizeof(long) - 1) / sizeof(long));
  msg[0] = (long)(int64_t)a[4];

  if (n && !m.read(a[1], msg.data() + 1, n))
    return -darwin::BAD_ADDRESS;

  int64_t r;

  blocking((int)a[3] & IPC_NOWAIT, r,
           [&](int flags) { return result(msgsnd(id, msg.data(), n, flags)); });
  return r;
}

// msgrcv(id, text, size, flags, type, mtype out)
int64_t SystemVIpc::msgReceive(const Args &a) {
  Memory &m = machine.mem();
  const int id = (int)a[0];
  const size_t n = std::min<uint64_t>(a[2], MaxMessage);
  const long type = (long)(int64_t)a[4];
  std::vector<long> msg(1 + (n + sizeof(long) - 1) / sizeof(long));
  int64_t r;

  blocking((int)a[3] & (IPC_NOWAIT | MSG_NOERROR), r, [&](int flags) {
    return result(msgrcv(id, msg.data(), n, type, flags));
  });

  if (r >= 0) {
    int64_t mtype = msg[0];

    if ((r && !m.store(a[1], msg.data() + 1, (size_t)r)) ||
        !m.store(a[5], &mtype, 8)) {
      r = -darwin::BAD_ADDRESS;
    }
  }

  return r;
}

// msgctl(id, cmd, status)
int64_t SystemVIpc::msgControl(const Args &a) {
  Memory &m = machine.mem();
  const int id = (int)a[0];
  uint64_t st[IPC_MRUN_WORDS] = {0};
  const int cmd = (int)a[1];
  msqid_ds ds;

  if (cmd == IPC_RMID)
    return result(msgctl(id, IPC_RMID, nullptr));

  if (cmd != IPC_STAT && cmd != IPC_SET)
    return -darwin::INVALID_ARGUMENT;

  if (msgctl(id, IPC_STAT, &ds) < 0)
    return result(-1);

  if (cmd == IPC_SET) {
    if (!m.read(a[2], st, sizeof st))
      return -darwin::BAD_ADDRESS;

    setPerm(st, ds.msg_perm);
    ds.msg_qbytes = st[IPC_MRUN_QBYTES];
    return result(msgctl(id, IPC_SET, &ds));
  }

  statPerm(ds.msg_perm, st);
#ifdef __linux__
  st[IPC_MRUN_CBYTES] = ds.__msg_cbytes;
#else
  st[IPC_MRUN_CBYTES] = ds.msg_cbytes;
#endif
  st[IPC_MRUN_COUNT] = ds.msg_qnum;
  st[IPC_MRUN_QBYTES] = ds.msg_qbytes;
  st[IPC_MRUN_LPID] = ds.msg_lspid;
  st[IPC_MRUN_CPID] = ds.msg_lrpid;
  st[IPC_MRUN_OTIME] = ds.msg_stime;
  st[IPC_MRUN_RTIME] = ds.msg_rtime;
  st[IPC_MRUN_CTIME] = ds.msg_ctime;
  return m.store(a[2], st, sizeof st) ? 0 : -darwin::BAD_ADDRESS;
}

int64_t SystemVIpc::serve(uint64_t op, uint64_t block) {
  Args a;

  if (!machine.mem().read(block, a, sizeof a))
    return -darwin::BAD_ADDRESS;

  switch (op) {
  case IPC_MRUN_SEMGET:
    return semGet(a);
  case IPC_MRUN_SEMOP:
    return semOp(a);
  case IPC_MRUN_SEMCTL:
    return semControl(a);
  case IPC_MRUN_SHMGET:
    return shmGet(a);
  case IPC_MRUN_SHMAT: // shmat(id, addr, flags)
    return shmAttach(a);
  case IPC_MRUN_SHMDT: // shmdt(addr)
    return space.detachShm(a[0]);
  case IPC_MRUN_SHMCTL:
    return shmControl(a);
  case IPC_MRUN_MSGGET:
    return msgGet(a);
  case IPC_MRUN_MSGSND:
    return msgSend(a);
  case IPC_MRUN_MSGRCV:
    return msgReceive(a);
  case IPC_MRUN_MSGCTL:
    return msgControl(a);
  default:
    return -darwin::INVALID_ARGUMENT;
  }
}
