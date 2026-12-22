// Call::RenameFlags: renameatx_np. The block is {fromfd, from, tofd, to, flags}; a negative result is -errno of Darwin.
#include "core/machine.h"
#include "host.h"
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <string>
#ifdef __APPLE__
#include <sys/stdio.h>
#else
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace {
// The flags of Darwin (sys/stdio.h). RENAME_SECLUDE, NOFOLLOW_ANY and RESOLVE_BENEATH have no counterpart here.
constexpr uint64_t Secluded = 1, Swap = 2, Exclusive = 4, NoFollowAny = 0x10, ResolveBeneath = 0x20;
constexpr int ENotSup = 45; // ENOTSUP of Darwin
} // namespace

void Syscalls::sysRenameFlags(uint64_t block) {
  Memory& m = machine.mem();
  int64_t a[5];

  if (!m.read(block, a, sizeof a)) {
    machine.setRet(-EFAULT);
    return;
  }

  const uint64_t flags = (uint32_t)a[4];

  if ((flags & ~(Secluded | Swap | Exclusive | NoFollowAny | ResolveBeneath)) || (flags & (Swap | Exclusive)) == (Swap | Exclusive)) {
    machine.setRet(-darwin::InvalidArgument);
    return;
  }

  if (flags & (Secluded | NoFollowAny | ResolveBeneath)) {
    machine.setRet(-ENotSup);
    return;
  }

  std::string from = m.cstring(a[1]), to = m.cstring(a[3]);
  int dirfd = AT_FDCWD, dirfd2 = AT_FDCWD;

  // A directory descriptor does not matter for an absolute path.
  if ((from[0] != '/' && !hostFd(a[0], dirfd)) || (to[0] != '/' && !hostFd(a[2], dirfd2))) {
    machine.setRet(-darwin::BadDescriptor);
    return;
  }

  int rc;
#ifdef __APPLE__
  rc = machine.unlocked([&] { return renameatx_np(dirfd, from.c_str(), dirfd2, to.c_str(), (unsigned)flags); });
#elif defined(__linux__)
  const unsigned hostFlags = (flags & Swap ? 2 : 0) | (flags & Exclusive ? 1 : 0); // RENAME_EXCHANGE, RENAME_NOREPLACE
  rc = machine.unlocked([&] { return (int)syscall(SYS_renameat2, dirfd, from.c_str(), dirfd2, to.c_str(), hostFlags); });
#else
  if (flags) {
    machine.setRet(-ENotSup);
    return;
  }

  rc = machine.unlocked([&] { return renameat(dirfd, from.c_str(), dirfd2, to.c_str()); });
#endif
  machine.setRet(rc ? -fileError(errno) : 0);
}
