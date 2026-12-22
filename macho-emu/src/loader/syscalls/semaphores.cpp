// POSIX named semaphores (sem_open and the rest): Call::SemOpen and Call::Sem.
//
// A guest semaphore is a named semaphore of the host, so that other guest processes (and their loaders) share it. The
// host name is "/macho-emu-sem." and the Darwin name in hex: Darwin's names are plain strings ("a", "/a" and "/a/b"
// are three different semaphores) that host names cannot hold. The runtime gets a number that indexes `sems`.
//
// A wait that would block with green threads (Unicorn, --native --green-threads) and other threads must not stop
// them: the loader waits a millisecond, then the thread yields and the runtime calls again (-SemRetry, the value of
// -EMU_NET_RETRY). With one thread or real threads the host call blocks; it waits in slices so that the program can
// still end (--timeout). A signal of the guest ends a wait with EINTR.
#include "core/machine.h"
#include "host.h"
#include <cerrno>
#include <ctime>
#include <fcntl.h>
#include <semaphore.h>

namespace {
enum SemOp { Close = 0, Post = 1, TryWait = 2, Wait = 3, Unlink = 4 };
enum { SemRetry = 0x4000, NameMax = 30, ValueMax = 32767 };
// <errno.h> of Darwin.
enum { NoEntry = 2, Exists = 17, TooMany = 24 };

int semError(int e) {
  switch (e) {
    case ENOENT:
      return NoEntry;
    case EEXIST:
      return Exists;
    case EACCES:
    case EPERM:
      return darwin::PermissionDenied;
    case EMFILE:
    case ENFILE:
      return TooMany;
    case EAGAIN:
      return darwin::TryAgain;
    case ENAMETOOLONG:
      return darwin::NameTooLong;
    default:
      return darwin::InvalidArgument;
  }
}

std::string hostName(const std::string& name) {
  static const char hex[] = "0123456789abcdef";
  std::string h = "/macho-emu-sem.";

  for (unsigned char c : name) {
    h += hex[c >> 4];
    h += hex[c & 15];
  }

  return h;
}

// The guest's name, or false when it is too long (ENAMETOOLONG) or unreadable.
bool guestName(Memory& m, uint64_t addr, std::string& name, int& error) {
  name.clear();

  for (size_t i = 0; i <= NameMax; i++) {
    char c;

    if (!m.read(addr + i, &c, 1)) {
      error = 14; // EFAULT
      return false;
    }

    if (!c) {
      return true;
    }

    name += c;
  }

  error = darwin::NameTooLong;
  return false;
}
} // namespace

// sem_open(name, oflag, mode, value): the number of the semaphore, or -errno.
void Syscalls::sysSemOpen(uint64_t nameAddr, uint64_t oflag, uint64_t mode, uint64_t value) {
  std::string name;
  int error = 0;

  if (!guestName(machine.mem(), nameAddr, name, error)) {
    machine.setRet(-error);
    return;
  }

  int flags = (oflag & darwin::Create ? O_CREAT : 0) | (oflag & darwin::Exclusive ? O_EXCL : 0);

  if ((flags & O_CREAT) && (uint32_t)value > ValueMax) {
    machine.setRet(-darwin::InvalidArgument);
    return;
  }

  sem_t* s = sem_open(hostName(name).c_str(), flags, (mode_t)(mode & 07777), (unsigned)value);

  if (s == SEM_FAILED) {
    machine.setRet(-semError(errno));
    return;
  }

  size_t i = 0;

  while (i < sems.size() && sems[i]) {
    i++;
  }

  if (i == sems.size()) {
    sems.push_back(nullptr);
  }

  sems[i] = s;
  machine.setRet(i);
}

// The other calls: OP on the semaphore number ARG (sem_unlink: ARG is the name).
void Syscalls::sysSem(uint64_t op, uint64_t arg) {
  if (op == Unlink) {
    std::string name;
    int error = 0;

    if (!guestName(machine.mem(), arg, name, error)) {
      machine.setRet(-error);
    } else {
      machine.setRet(sem_unlink(hostName(name).c_str()) == 0 ? 0 : -semError(errno));
    }

    return;
  }

  if (arg >= sems.size() || !sems[arg]) {
    machine.setRet(-darwin::BadDescriptor);
    return;
  }

  sem_t* s = (sem_t*)sems[arg];
  int r;

  switch (op) {
    case Close:
      sem_close(s);
      sems[arg] = nullptr;
      machine.setRet(0);
      return;

    case Post:
      machine.setRet(sem_post(s) == 0 ? 0 : -semError(errno));
      return;

    case TryWait:
      machine.setRet(sem_trywait(s) == 0 ? 0 : -semError(errno));
      return;

    case Wait:
      while ((r = sem_trywait(s)) != 0 && errno == EINTR) {
      }

      if (r == 0) {
        machine.setRet(0);
        return;
      }

      {
        bool green = cooperative();
        timespec t;
        clock_gettime(CLOCK_REALTIME, &t);
        t.tv_nsec += green ? 1000000 : 100000000;

        if (t.tv_nsec >= 1000000000) {
          t.tv_sec++;
          t.tv_nsec -= 1000000000;
        }

        // Darwin's sem_wait fails with EINTR after a handler, also one with SA_RESTART.
        if (int64_t g = machine.blockingCall(false, r, [&] { return sem_timedwait(s, &t); })) {
          machine.setRet(g);
          return;
        }

        if (r == 0) {
          machine.setRet(0);
        } else if (green) {
          yieldRetry();
        } else {
          machine.setRet(-SemRetry);
        }
      }

      return;

    default:
      machine.setRet(-darwin::InvalidArgument);
      return;
  }
}
