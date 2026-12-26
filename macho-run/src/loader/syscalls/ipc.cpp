// System V semaphores, shared memory and message queues: the objects of the host, with Darwin's numbers and errno
// values. The operations and the status words are those of macho-runtime/include/emuipc.h. With the green threads a
// call that would block is tried without waiting, and the runtime calls again after another thread ran.
#include "core/machine.h"
#include "host.h"
#include <cerrno>
#include <cstring>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <unistd.h>
#include <vector>

#include "../../macho-runtime/include/emuipc.h"

namespace {
// <sys/ipc.h>, <sys/sem.h> and <sys/shm.h> of Darwin. IPC_CREAT, IPC_EXCL, IPC_NOWAIT, IPC_RMID, IPC_SET, IPC_STAT,
// SEM_UNDO, MSG_NOERROR, SHM_RDONLY and SHM_RND have the same values on Linux.
enum { D_GETNCNT = 3, D_GETPID = 4, D_GETVAL = 5, D_GETALL = 6, D_GETZCNT = 7, D_SETVAL = 8, D_SETALL = 9 };
enum { D_EINVAL = 22, D_ENOMEM = 12, D_EFAULT = 14, D_EIDRM = 90, D_ENOMSG = 91 };
const size_t MaxMessage = 1 << 20; // above the msgmax of any host

// The headers of macOS and OpenBSD declare it.
#if !defined(__APPLE__) && !defined(__OpenBSD__)
union semun {
  int val;
  semid_ds* buf;
  unsigned short* array;
};
#endif

int ipcError(int error) {
#ifndef __APPLE__
  if (error == EIDRM) {
    return D_EIDRM;
  }

  if (error == ENOMSG) {
    return D_ENOMSG;
  }
#endif
  return processError(error);
}

int64_t result(long r) {
  return r < 0 ? -ipcError(errno) : r;
}

void statPerm(const ipc_perm& p, uint64_t* s) {
  s[IPC_EMU_UID] = p.uid;
  s[IPC_EMU_GID] = p.gid;
  s[IPC_EMU_CUID] = p.cuid;
  s[IPC_EMU_CGID] = p.cgid;
  s[IPC_EMU_MODE] = p.mode & 0777;
}

void setPerm(const uint64_t* s, ipc_perm& p) {
  p.uid = (uid_t)s[IPC_EMU_UID];
  p.gid = (gid_t)s[IPC_EMU_GID];
  p.mode = s[IPC_EMU_MODE] & 0777;
}
} // namespace

void Syscalls::sysIpc(uint64_t op, uint64_t block) {
  uint64_t a[8];

  if (!machine.mem().read(block, a, sizeof a)) {
    machine.setRet(-D_EFAULT);
    return;
  }

  Memory& m = machine.mem();
  const int id = (int)a[0];
  uint64_t st[IPC_EMU_WORDS] = {0};

  // A blocking call of the host: CALL(FLAGS) returns -errno of Darwin or the result, and leaves errno. A signal ends it
  // with EINTR, also after a handler with SA_RESTART. False: retry later.
  auto blocking = [&](int flags, int64_t& r, auto call) {
    if (flags & IPC_NOWAIT) {
      r = call(flags);
    } else if (cooperative()) {
      r = call(flags | IPC_NOWAIT);

      if (r == -darwin::TryAgain || r == -D_ENOMSG) {
        if (int64_t g = interruptedRetry(false)) {
          r = g;
          return true;
        }

        usleep(1000);
        yieldRetry(); // sets the result -EMU_IPC_RETRY
        return false;
      }
    } else {
      if (int64_t g = machine.blockingCall(false, r, [&] { return call(flags); })) {
        r = g;
      }
    }

    return true;
  };

  switch (op) {
    case IPC_EMU_SEMGET:
      machine.setRet(result(semget((key_t)a[0], (int)a[1], (int)a[2])));
      return;

    case IPC_EMU_SEMOP: { // semop(id, sops, nsops): struct sembuf is the same
      if (a[2] == 0 || a[2] > 4096) {
        machine.setRet(a[2] ? -7 /* E2BIG */ : -D_EINVAL);
        return;
      }

      std::vector<sembuf> ops(a[2]);

      if (!m.read(a[1], ops.data(), ops.size() * sizeof(sembuf))) {
        machine.setRet(-D_EFAULT);
        return;
      }

      // IPC_NOWAIT is a flag of each operation.
      bool nowait = false;

      for (auto& o : ops) {
        nowait |= (o.sem_flg & IPC_NOWAIT) != 0;
      }

      int64_t r;

      if (blocking(nowait ? IPC_NOWAIT : 0, r, [&](int flags) {
            std::vector<sembuf> v = ops;

            for (auto& o : v) {
              o.sem_flg |= flags & IPC_NOWAIT;
            }

            return result(semop(id, v.data(), v.size()));
          })) {
        machine.setRet(r);
      }

      return;
    }

    case IPC_EMU_SEMCTL: { // semctl(id, semnum, cmd, value, array or status)
      const int num = (int)a[1], cmd = (int)a[2];
      semun u;
      u.val = 0;

      if (cmd == IPC_RMID) {
        machine.setRet(result(semctl(id, 0, IPC_RMID, u)));
        return;
      }

      if (cmd == D_GETPID || cmd == D_GETVAL || cmd == D_GETNCNT || cmd == D_GETZCNT) {
        int host = cmd == D_GETPID ? GETPID : cmd == D_GETVAL ? GETVAL : cmd == D_GETNCNT ? GETNCNT : GETZCNT;
        machine.setRet(result(semctl(id, num, host, u)));
        return;
      }

      if (cmd == D_SETVAL) {
        u.val = (int)a[3];
        machine.setRet(result(semctl(id, num, SETVAL, u)));
        return;
      }

      if (cmd != IPC_STAT && cmd != IPC_SET && cmd != D_GETALL && cmd != D_SETALL) {
        machine.setRet(-D_EINVAL);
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
        st[IPC_EMU_COUNT] = ds.sem_nsems;
        st[IPC_EMU_OTIME] = ds.sem_otime;
        st[IPC_EMU_CTIME] = ds.sem_ctime;
        machine.setRet(m.write(a[3], st, sizeof st) ? 0 : -D_EFAULT);
        return;
      }

      std::vector<unsigned short> values(ds.sem_nsems);
      u.array = values.data();

      if (cmd == D_SETALL) {
        if (!m.read(a[3], values.data(), values.size() * 2)) {
          machine.setRet(-D_EFAULT);
          return;
        }

        machine.setRet(result(semctl(id, 0, SETALL, u)));
        return;
      }

      int r = semctl(id, 0, GETALL, u);
      machine.setRet(r < 0 ? result(r) : m.write(a[3], values.data(), values.size() * 2) ? 0 : -D_EFAULT);
      return;
    }

    case IPC_EMU_SHMGET:
      machine.setRet(result(shmget((key_t)a[0], (size_t)a[1], (int)a[2])));
      return;

    case IPC_EMU_SHMAT:
      machine.setRet(shmAttach(id, a[1], (int)a[2]));
      return;

    case IPC_EMU_SHMDT: {
      auto it = shmMaps.find(a[0]);

      if (it == shmMaps.end()) {
        machine.setRet(-D_EINVAL);
        return;
      }

      unmapRange(it->first, it->first + it->second); // forgets the entry
      machine.setRet(0);
      return;
    }

    case IPC_EMU_SHMCTL: { // shmctl(id, cmd, status)
      const int cmd = (int)a[1];
      shmid_ds ds;

      if (cmd == IPC_RMID) {
        machine.setRet(result(shmctl(id, IPC_RMID, nullptr)));
        return;
      }

      if (cmd != IPC_STAT && cmd != IPC_SET) {
        machine.setRet(-D_EINVAL);
        return;
      }

      if (shmctl(id, IPC_STAT, &ds) < 0) {
        machine.setRet(result(-1));
        return;
      }

      if (cmd == IPC_SET) {
        if (!m.read(a[2], st, sizeof st)) {
          machine.setRet(-D_EFAULT);
          return;
        }

        setPerm(st, ds.shm_perm);
        machine.setRet(result(shmctl(id, IPC_SET, &ds)));
        return;
      }

      statPerm(ds.shm_perm, st);
      st[IPC_EMU_COUNT] = ds.shm_segsz;
      st[IPC_EMU_LPID] = ds.shm_lpid;
      st[IPC_EMU_CPID] = ds.shm_cpid;
      // The native runner attaches a segment twice (in this process and in the helper): count it once.
      uint64_t own = 0;

      for (auto& s : shmIds) {
        own += machine.options().native && s.second == id;
      }

      st[IPC_EMU_NATTCH] = ds.shm_nattch - std::min<uint64_t>(own, ds.shm_nattch);
      st[IPC_EMU_OTIME] = ds.shm_atime;
      st[IPC_EMU_RTIME] = ds.shm_dtime;
      st[IPC_EMU_CTIME] = ds.shm_ctime;
      machine.setRet(m.write(a[2], st, sizeof st) ? 0 : -D_EFAULT);
      return;
    }

    case IPC_EMU_MSGGET:
      machine.setRet(result(msgget((key_t)a[0], (int)a[1])));
      return;

    case IPC_EMU_MSGSND: { // msgsnd(id, text, size, flags, type): a message of the host is its long and the text
      const size_t n = a[2];

      if (n > MaxMessage) {
        machine.setRet(-D_EINVAL);
        return;
      }

      std::vector<long> msg(1 + (n + sizeof(long) - 1) / sizeof(long));
      msg[0] = (long)(int64_t)a[4];

      if (n && !m.read(a[1], msg.data() + 1, n)) {
        machine.setRet(-D_EFAULT);
        return;
      }

      int64_t r;

      if (blocking((int)a[3] & IPC_NOWAIT, r, [&](int flags) { return result(msgsnd(id, msg.data(), n, flags)); })) {
        machine.setRet(r);
      }

      return;
    }

    case IPC_EMU_MSGRCV: { // msgrcv(id, text, size, flags, type, mtype out)
      const size_t n = std::min<uint64_t>(a[2], MaxMessage);
      const long type = (long)(int64_t)a[4];
      std::vector<long> msg(1 + (n + sizeof(long) - 1) / sizeof(long));
      int64_t r;

      if (!blocking((int)a[3] & (IPC_NOWAIT | MSG_NOERROR), r,
                    [&](int flags) { return result(msgrcv(id, msg.data(), n, type, flags)); })) {
        return;
      }

      if (r >= 0) {
        int64_t mtype = msg[0];

        if ((r && !m.write(a[1], msg.data() + 1, (size_t)r)) || !m.write(a[5], &mtype, 8)) {
          r = -D_EFAULT;
        }
      }

      machine.setRet(r);
      return;
    }

    case IPC_EMU_MSGCTL: { // msgctl(id, cmd, status)
      const int cmd = (int)a[1];
      msqid_ds ds;

      if (cmd == IPC_RMID) {
        machine.setRet(result(msgctl(id, IPC_RMID, nullptr)));
        return;
      }

      if (cmd != IPC_STAT && cmd != IPC_SET) {
        machine.setRet(-D_EINVAL);
        return;
      }

      if (msgctl(id, IPC_STAT, &ds) < 0) {
        machine.setRet(result(-1));
        return;
      }

      if (cmd == IPC_SET) {
        if (!m.read(a[2], st, sizeof st)) {
          machine.setRet(-D_EFAULT);
          return;
        }

        setPerm(st, ds.msg_perm);
        ds.msg_qbytes = st[IPC_EMU_QBYTES];
        machine.setRet(result(msgctl(id, IPC_SET, &ds)));
        return;
      }

      statPerm(ds.msg_perm, st);
#ifdef __linux__
      st[IPC_EMU_CBYTES] = ds.__msg_cbytes;
#else
      st[IPC_EMU_CBYTES] = ds.msg_cbytes;
#endif
      st[IPC_EMU_COUNT] = ds.msg_qnum;
      st[IPC_EMU_QBYTES] = ds.msg_qbytes;
      st[IPC_EMU_LPID] = ds.msg_lspid;
      st[IPC_EMU_CPID] = ds.msg_lrpid;
      st[IPC_EMU_OTIME] = ds.msg_stime;
      st[IPC_EMU_RTIME] = ds.msg_rtime;
      st[IPC_EMU_CTIME] = ds.msg_ctime;
      machine.setRet(m.write(a[2], st, sizeof st) ? 0 : -D_EFAULT);
      return;
    }

    default:
      machine.setRet(-D_EINVAL);
  }
}

// shmat: the segment at ADDR (SHM_RND rounds it down) or at a free address of the area of mmap. Returns the address
// or -errno.
int64_t Syscalls::shmAttach(int id, uint64_t addr, int flags) {
  Memory& m = machine.mem();
  uint64_t page = machine.arch().page;
  shmid_ds ds;

  if (shmctl(id, IPC_STAT, &ds) < 0) {
    return -ipcError(errno);
  }

  initMaps();
  uint64_t size = roundup((uint64_t)ds.shm_segsz, page);
  bool readOnly = flags & SHM_RDONLY;
  AddrRanges* r = machine.arch().wide ? &highMap : &lowMap;
  auto unused = [](uint64_t, uint64_t) {};

  if (addr) {
    if (flags & SHM_RND) {
      addr -= addr % page;
    }

    if (addr % page || addr + size < addr ||
        (!r->contains(addr, addr + size) && !(r = &lowMap)->contains(addr, addr + size))) {
      return -D_EINVAL;
    }

    uint8_t b;

    for (uint64_t p = addr; p < addr + size; p += page) {
      if (m.read(p, &b, 1)) {
        return -D_EINVAL;
      }
    }

    r->take(addr, addr + size, page, unused);
  } else if (!r->alloc(size, page, &addr)) {
    return -D_ENOMEM;
  }

  if (!m.mapShm(addr, size, readOnly ? MEM_R : MEM_R | MEM_W, id, ds.shm_segsz, readOnly)) {
    r->release(addr, addr + size, page, unused);
    return -D_ENOMEM;
  }

  shmMaps[addr] = size;
  shmIds[addr] = id;
  fileMaps[addr] = {addr + size, !readOnly}; // mprotect refuses to make a read-only attachment writable
  return (int64_t)addr;
}
