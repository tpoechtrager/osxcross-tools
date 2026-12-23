// POSIX named semaphores (sem_open and the rest): Call::SemOpen and Call::Sem.
//
// A guest semaphore is a named semaphore of the host, so that other guest processes (and their loaders) share it. The
// host name is "/macho-run-sem." and the Darwin name in hex (a macOS host: a hash of it): Darwin's names are plain
// strings ("a", "/a" and "/a/b" are three different semaphores) that host names cannot hold. The runtime gets a
// number that indexes `sems`.
//
// A wait that would block with green threads (Unicorn, --native --green-threads) and other threads must not stop
// them: the loader waits a millisecond, then the thread yields and the runtime calls again (-SemRetry, the value of
// -EMU_NET_RETRY). With one thread or real threads the host call blocks; it waits in slices so that the program can
// still end (--timeout). A signal of the guest ends a wait with EINTR.
#include "core/machine.h"
#include "host.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <ctime>
#include <fcntl.h>
#include <cstdio>
#include <cstdlib>
#include <semaphore.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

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
#ifdef __APPLE__
  // A name of the host has at most 31 characters: a hash (FNV-1a) of the guest's name stands for it.
  uint64_t hash = 0xcbf29ce484222325ull;

  for (unsigned char c : name) {
    hash = (hash ^ c) * 0x100000001b3ull;
  }

  char host[32];
  snprintf(host, sizeof host, "/macho-run.%016llx", (unsigned long long)hash);
  return host;
#else
  static const char hex[] = "0123456789abcdef";
  std::string h = "/macho-run-sem.";

  for (unsigned char c : name) {
    h += hex[c >> 4];
    h += hex[c & 15];
  }

  return h;
#endif
}

// glibc keeps named semaphores as files in /dev/shm. A chroot or a container may not have it (sem_open then fails with
// ENOENT). The loader puts the same files into this directory instead. Empty: the host has named semaphores.
const std::string& fallbackDir() {
#ifdef __linux__
  static const std::string dir = [] {
    const char* tmp = getenv("TMPDIR");

    if (access("/dev/shm", W_OK | X_OK) == 0) {
      return std::string();
    }

    // /tmp first: processes with another TMPDIR share the semaphores too.
    return std::string(access("/tmp", W_OK | X_OK) != 0 && tmp && *tmp ? tmp : "/tmp");
  }();
#else
  static const std::string dir;
#endif
  return dir;
}

#ifdef __linux__
// Creates FILE with a semaphore in it. The file gets its name when it is complete. False: errno.
bool createSem(const std::string& file, mode_t mode, unsigned value) {
  // Not mkstemp: open applies the umask to MODE. Reading the umask means changing it, and other threads create files
  // meanwhile.
  static std::atomic<unsigned> number;
  std::string temp;
  int fd;

  do {
    temp = file + "." + std::to_string(getpid()) + "." + std::to_string(number++);
    fd = open(temp.c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, mode);
  } while (fd < 0 && errno == EEXIST);

  sem_t s;

  if (fd < 0) {
    return false;
  }

  bool ok = sem_init(&s, 1, value) == 0 && write(fd, &s, sizeof s) == (ssize_t)sizeof s &&
            link(temp.c_str(), file.c_str()) == 0;
  int e = errno;
  close(fd);
  unlink(temp.c_str());
  errno = e;
  return ok;
}
#endif

sem_t* openSem(const std::string& name, int flags, mode_t mode, unsigned value) {
#ifdef __linux__
  if (!fallbackDir().empty()) {
    const std::string file = fallbackDir() + name;

    for (;;) {
      if ((flags & O_CREAT) && !createSem(file, mode, value) && (errno != EEXIST || (flags & O_EXCL))) {
        return SEM_FAILED;
      }

      int fd = open(file.c_str(), O_RDWR | O_CLOEXEC | O_NOFOLLOW);

      if (fd < 0) {
        if (errno == ENOENT && (flags & O_CREAT)) {
          continue; // unlinked meanwhile
        }

        return SEM_FAILED;
      }

      struct stat st;
      void* p = MAP_FAILED;

      if (fstat(fd, &st) == 0 && st.st_size == (off_t)sizeof(sem_t)) {
        p = mmap(nullptr, sizeof(sem_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
      } else {
        errno = EINVAL;
      }

      int e = errno;
      close(fd);
      errno = e;
      return p == MAP_FAILED ? SEM_FAILED : (sem_t*)p;
    }
  }
#endif
  return sem_open(name.c_str(), flags, mode, value);
}

int closeSem(sem_t* s) {
  return fallbackDir().empty() ? sem_close(s) : munmap(s, sizeof *s);
}

int unlinkSem(const std::string& name) {
  return fallbackDir().empty() ? sem_unlink(name.c_str()) : unlink((fallbackDir() + name).c_str());
}

// sem_timedwait of S until END (CLOCK_REALTIME). macOS has none: it polls, with growing pauses. A signal ends the
// pause, so the call fails with EINTR as sem_timedwait does.
int timedWait(sem_t* s, const timespec& end) {
#ifdef __APPLE__
  for (long pause = 20000;; pause = std::min(2 * pause, 1000000L)) {
    if (sem_trywait(s) == 0) {
      return 0;
    }

    if (errno != EAGAIN) {
      return -1;
    }

    timespec now;
    clock_gettime(CLOCK_REALTIME, &now);

    if (now.tv_sec > end.tv_sec || (now.tv_sec == end.tv_sec && now.tv_nsec >= end.tv_nsec)) {
      errno = ETIMEDOUT;
      return -1;
    }

    const timespec d = {0, pause};

    if (nanosleep(&d, nullptr) != 0) {
      return -1;
    }
  }
#else
  return sem_timedwait(s, &end);
#endif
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

  sem_t* s = openSem(hostName(name), flags, (mode_t)(mode & 07777), (unsigned)value);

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
      machine.setRet(unlinkSem(hostName(name)) == 0 ? 0 : -semError(errno));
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
      closeSem(s);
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
        if (int64_t g = machine.blockingCall(false, r, [&] { return timedWait(s, t); })) {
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
