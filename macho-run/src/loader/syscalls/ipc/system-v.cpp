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

// System V semaphores, shared memory and message queues: the objects of the
// host, with Darwin's numbers and errno values. The operations and the status
// words are those of macho-runtime/include/mrunipc.h. With the green threads a
// call that would block is tried without waiting first and then waits on
// another thread of the loader.
#include "core/machine.h"
#include "syscalls/blocking.h"
#include "syscalls/memory/address-space.h"
#include "syscalls/syscalls.h"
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

void Syscalls::sysIpc(uint64_t op, uint64_t block) {
  uint64_t a[8];

  if (!machine.mem().read(block, a, sizeof a)) {
    machine.setRet(-darwin::BAD_ADDRESS);
    return;
  }

  Memory &m = machine.mem();
  const int id = (int)a[0];
  uint64_t st[IPC_MRUN_WORDS] = {0};

  // A blocking call of the host: CALL(FLAGS) returns -errno of Darwin or the
  // result, and leaves errno. A signal ends it with EINTR, also after a handler
  // with SA_RESTART.
  auto blocking = [&](int flags, int64_t &r, auto call) {
    if (flags & IPC_NOWAIT) {
      r = call(flags);
    } else if (int64_t g = blockingCall(
                   machine, false, r, [&] { return call(flags); },
                   [&] { return call(flags | IPC_NOWAIT); })) {
      r = g;
    }
  };

  switch (op) {
  case IPC_MRUN_SEMGET:
    machine.setRet(result(semget((key_t)a[0], (int)a[1], (int)a[2])));
    return;

  case IPC_MRUN_SEMOP: { // semop(id, sops, nsops): struct sembuf is the same
    if (a[2] == 0 || a[2] > 4096) {
      machine.setRet(a[2] ? -darwin::ARGUMENT_LIST_TOO_LONG
                          : -darwin::INVALID_ARGUMENT);
      return;
    }

    std::vector<sembuf> ops(a[2]);

    if (!m.read(a[1], ops.data(), ops.size() * sizeof(sembuf))) {
      machine.setRet(-darwin::BAD_ADDRESS);
      return;
    }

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
    machine.setRet(r);
    return;
  }

  case IPC_MRUN_SEMCTL: { // semctl(id, semnum, cmd, value, array or status)
    const int num = (int)a[1], cmd = (int)a[2];
    semun u;
    u.val = 0;

    if (cmd == IPC_RMID) {
      machine.setRet(result(semctl(id, 0, IPC_RMID, u)));
      return;
    }

    if (cmd == D_GETPID || cmd == D_GETVAL || cmd == D_GETNCNT ||
        cmd == D_GETZCNT) {
      int host = cmd == D_GETPID    ? GETPID
                 : cmd == D_GETVAL  ? GETVAL
                 : cmd == D_GETNCNT ? GETNCNT
                                    : GETZCNT;
      machine.setRet(result(semctl(id, num, host, u)));
      return;
    }

    if (cmd == D_SETVAL) {
      u.val = (int)a[3];
      machine.setRet(result(semctl(id, num, SETVAL, u)));
      return;
    }

    if (cmd != IPC_STAT && cmd != IPC_SET && cmd != D_GETALL &&
        cmd != D_SETALL) {
      machine.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    semid_ds ds;
    u.buf = &ds;

    if (cmd == IPC_SET) {
      if (!m.read(a[3], st, sizeof st) || semctl(id, 0, IPC_STAT, u) < 0) {
        machine.setRet(result(-1));
        return;
      }

      setPerm(st, ds.sem_perm);
      machine.setRet(result(semctl(id, 0, IPC_SET, u)));
      return;
    }

    // IPC_STAT, and the number of semaphores for GETALL and SETALL.
    if (semctl(id, 0, IPC_STAT, u) < 0) {
      machine.setRet(result(-1));
      return;
    }

    if (cmd == IPC_STAT) {
      statPerm(ds.sem_perm, st);
      st[IPC_MRUN_COUNT] = ds.sem_nsems;
      st[IPC_MRUN_OTIME] = ds.sem_otime;
      st[IPC_MRUN_CTIME] = ds.sem_ctime;
      machine.setRet(m.store(a[3], st, sizeof st) ? 0 : -darwin::BAD_ADDRESS);
      return;
    }

    std::vector<unsigned short> values(ds.sem_nsems);
    u.array = values.data();

    if (cmd == D_SETALL) {
      if (!m.read(a[3], values.data(), values.size() * 2)) {
        machine.setRet(-darwin::BAD_ADDRESS);
        return;
      }

      machine.setRet(result(semctl(id, 0, SETALL, u)));
      return;
    }

    int r = semctl(id, 0, GETALL, u);
    machine.setRet(r < 0 ? result(r)
                   : m.store(a[3], values.data(), values.size() * 2)
                       ? 0
                       : -darwin::BAD_ADDRESS);
    return;
  }

  case IPC_MRUN_SHMGET:
    machine.setRet(result(shmget((key_t)a[0], (size_t)a[1], (int)a[2])));
    return;

  case IPC_MRUN_SHMAT:
    machine.setRet(shmAttach(id, a[1], (int)a[2]));
    return;

  case IPC_MRUN_SHMDT: {
    auto it = space.shmMaps.find(a[0]);

    if (it == space.shmMaps.end()) {
      machine.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    space.unmapRange(it->first, it->first + it->second); // forgets the entry
    machine.setRet(0);
    return;
  }

  case IPC_MRUN_SHMCTL: { // shmctl(id, cmd, status)
    const int cmd = (int)a[1];
    shmid_ds ds;

    if (cmd == IPC_RMID) {
      machine.setRet(result(shmctl(id, IPC_RMID, nullptr)));
      return;
    }

    if (cmd != IPC_STAT && cmd != IPC_SET) {
      machine.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    if (shmctl(id, IPC_STAT, &ds) < 0) {
      machine.setRet(result(-1));
      return;
    }

    if (cmd == IPC_SET) {
      if (!m.read(a[2], st, sizeof st)) {
        machine.setRet(-darwin::BAD_ADDRESS);
        return;
      }

      setPerm(st, ds.shm_perm);
      machine.setRet(result(shmctl(id, IPC_SET, &ds)));
      return;
    }

    statPerm(ds.shm_perm, st);
    st[IPC_MRUN_COUNT] = ds.shm_segsz;
    st[IPC_MRUN_LPID] = ds.shm_lpid;
    st[IPC_MRUN_CPID] = ds.shm_cpid;
    // The native runner attaches a segment twice (in this process and in the
    // helper): count it once.
    uint64_t own = 0;

    for (auto &s : space.shmIds)
      own += machine.options().native && s.second == id;

    st[IPC_MRUN_NATTCH] =
        ds.shm_nattch - std::min<uint64_t>(own, ds.shm_nattch);
    st[IPC_MRUN_OTIME] = ds.shm_atime;
    st[IPC_MRUN_RTIME] = ds.shm_dtime;
    st[IPC_MRUN_CTIME] = ds.shm_ctime;
    machine.setRet(m.store(a[2], st, sizeof st) ? 0 : -darwin::BAD_ADDRESS);
    return;
  }

  case IPC_MRUN_MSGGET:
    machine.setRet(result(msgget((key_t)a[0], (int)a[1])));
    return;

  // msgsnd(id, text, size, flags, type): a message of the host is its long and
  // the text
  case IPC_MRUN_MSGSND: {
    const size_t n = a[2];

    if (n > MaxMessage) {
      machine.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    std::vector<long> msg(1 + (n + sizeof(long) - 1) / sizeof(long));
    msg[0] = (long)(int64_t)a[4];

    if (n && !m.read(a[1], msg.data() + 1, n)) {
      machine.setRet(-darwin::BAD_ADDRESS);
      return;
    }

    int64_t r;

    blocking((int)a[3] & IPC_NOWAIT, r, [&](int flags) {
      return result(msgsnd(id, msg.data(), n, flags));
    });
    machine.setRet(r);
    return;
  }

  case IPC_MRUN_MSGRCV: { // msgrcv(id, text, size, flags, type, mtype out)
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

    machine.setRet(r);
    return;
  }

  case IPC_MRUN_MSGCTL: { // msgctl(id, cmd, status)
    const int cmd = (int)a[1];
    msqid_ds ds;

    if (cmd == IPC_RMID) {
      machine.setRet(result(msgctl(id, IPC_RMID, nullptr)));
      return;
    }

    if (cmd != IPC_STAT && cmd != IPC_SET) {
      machine.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    if (msgctl(id, IPC_STAT, &ds) < 0) {
      machine.setRet(result(-1));
      return;
    }

    if (cmd == IPC_SET) {
      if (!m.read(a[2], st, sizeof st)) {
        machine.setRet(-darwin::BAD_ADDRESS);
        return;
      }

      setPerm(st, ds.msg_perm);
      ds.msg_qbytes = st[IPC_MRUN_QBYTES];
      machine.setRet(result(msgctl(id, IPC_SET, &ds)));
      return;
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
    machine.setRet(m.store(a[2], st, sizeof st) ? 0 : -darwin::BAD_ADDRESS);
    return;
  }

  default:
    machine.setRet(-darwin::INVALID_ARGUMENT);
  }
}

// shmat: the segment at ADDR (SHM_RND rounds it down) or at a free address of
// the area of mmap. Returns the address or -errno.
int64_t Syscalls::shmAttach(int id, uint64_t addr, int flags) {
  Memory &m = machine.mem();
  uint64_t page = machine.arch().page;
  shmid_ds ds;

  if (shmctl(id, IPC_STAT, &ds) < 0)
    return -ipcError(errno);

  space.initMaps();
  uint64_t size = roundup((uint64_t)ds.shm_segsz, page);
  bool readOnly = flags & SHM_RDONLY;
  AddrRanges *r = machine.arch().wide ? &space.highMap : &space.lowMap;
  auto unused = [](uint64_t, uint64_t) {};

  if (addr) {
    if (flags & SHM_RND)
      addr -= addr % page;

    if (addr % page || addr + size < addr ||
        (!r->contains(addr, addr + size) &&
         !(r = &space.lowMap)->contains(addr, addr + size))) {
      return -darwin::INVALID_ARGUMENT;
    }

    uint8_t b;

    for (uint64_t p = addr; p < addr + size; p += page)
      if (m.read(p, &b, 1))
        return -darwin::INVALID_ARGUMENT;

    r->take(addr, addr + size, page, unused);
  } else if (!r->alloc(size, page, &addr)) {
    return -darwin::NO_MEMORY;
  }

  if (!m.mapShm(addr, size, readOnly ? MEM_R : MEM_R | MEM_W, id, ds.shm_segsz,
                readOnly)) {
    r->release(addr, addr + size, page, unused);
    return -darwin::NO_MEMORY;
  }

  space.shmMaps[addr] = size;
  space.shmIds[addr] = id;
  // mprotect refuses to make a read-only attachment writable
  space.fileMaps[addr] = {addr + size, !readOnly};
  return (int64_t)addr;
}
