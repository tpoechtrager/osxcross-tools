#pragma once
#include <fcntl.h>
#include <cerrno>
#include <cstdint>
#include <string>
#include <sys/stat.h>
#ifdef __linux__
#include <sys/sysmacros.h>
#endif
#include "support/darwin-errors.h"

// File operations preserve zero. Process calls need an errno even if
// the host did not set one, and translate two additional Linux errors.
namespace darwin {
enum OpenFlag {
  NonBlock = 0x4,
  Append = 0x8,
  SharedLock = 0x10,
  ExclusiveLock = 0x20,
  Async = 0x40,
  Sync = 0x80,
  NoFollow = 0x100,
  Create = 0x200,
  Truncate = 0x400,
  Exclusive = 0x800,
  EventOnly = 0x8000,
  NoCtty = 0x20000,
  Directory = 0x100000,
  Symlink = 0x200000,
  DataSync = 0x400000,
  CloseOnExec = 0x1000000,
  NoFollowAny = 0x20000000
};

// Flags of the *at functions (sys/fcntl.h of Darwin). AT_FDCWD is -2.
enum AtFlag {
  Eaccess = 0x10,
  SymlinkNoFollow = 0x20,
  SymlinkFollow = 0x40,
  RemoveDir = 0x80
};
constexpr int AtFdCwd = -2;
} // namespace darwin

// The errno of Darwin for an error of a socket call of the host (net.cpp).
int socketError(int error);

// errno is ECONNRESET of a Unix stream socket: Linux reports it when the peer
// closed with unread data. Darwin has no such error, a read gets the end of the
// stream and a write EPIPE (net.cpp).
bool unixStreamReset(int fd);
// Whether errno is the ECONNRESET of a write to a stream socket, for which
// Darwin reports EPIPE.
bool sendReset(int fd);
// Linux waits in a send to a datagram socket of the AF_UNIX family whose
// receiver is full (EAGAIN with MSG_DONTWAIT); Darwin fails with ENOBUFS, also
// without O_NONBLOCK. True for such a socket: send with MSG_DONTWAIT and report
// it so.
bool sendsNoWait(int fd);
// Whether a socket has not had a peer: a write to it fails with ENOTCONN on
// Darwin, not with EPIPE.
bool neverConnected(int fd);

// The errno values of Darwin. A BSD host has them already. Linux numbers differ
// from 35 on (and EAGAIN is 11).
inline int fileError(int error) {
#if defined(__linux__)
  switch (error) {
  case EAGAIN:
    return darwin::WouldBlock;
  case EDEADLK:
    return darwin::Deadlock;
  case ENAMETOOLONG:
    return darwin::NameTooLong;
  case ENOLCK:
    return darwin::NoLocks;
  case ENOSYS:
    return darwin::NotImplemented;
  case ENOTEMPTY:
    return darwin::NotEmpty;
  case ELOOP:
    return darwin::TooManySymbolicLinks;
  case ENOMSG:
    return darwin::NoMessage;
  case EIDRM:
    return darwin::IdentifierRemoved;
  case ENOSTR:
    return darwin::NotStream;
  case ENODATA:
    return darwin::NoDataAvailable;
  case ETIME:
    return darwin::StreamTimeout;
  case ENOSR:
    return darwin::NoStreamResources;
  case EREMOTE:
    return darwin::TooManyRemoteLevels;
  case ENOLINK:
    return darwin::NoLink;
  case EPROTO:
    return darwin::ProtocolError;
  case EMULTIHOP:
    return darwin::Multihop;
  case EBADMSG:
    return darwin::BadMessage;
  case EOVERFLOW:
    return darwin::ValueTooLarge;
  case EILSEQ:
    return darwin::IllegalSequence;
  case EUSERS:
    return darwin::TooManyUsers;
  case ENOTSOCK:
    return darwin::NotSocket;
  case EDESTADDRREQ:
    return darwin::NoDestinationAddress;
  case EMSGSIZE:
    return darwin::MessageTooLong;
  case EPROTOTYPE:
    return darwin::WrongProtocolType;
  case ENOPROTOOPT:
    return darwin::NoProtocolOption;
  case EPROTONOSUPPORT:
    return darwin::ProtocolNotSupported;
  case ESOCKTNOSUPPORT:
    return darwin::SocketTypeNotSupported;
  case EOPNOTSUPP: // also ENOTSUP
    return darwin::NotSupported;
  case EPFNOSUPPORT:
    return darwin::ProtocolFamilyNotSupported;
  case EAFNOSUPPORT:
    return darwin::AddressFamilyNotSupported;
  case EADDRINUSE:
    return darwin::AddressInUse;
  case EADDRNOTAVAIL:
    return darwin::AddressNotAvailable;
  case ENETDOWN:
    return darwin::NetworkDown;
  case ENETUNREACH:
    return darwin::NetworkUnreachable;
  case ENETRESET:
    return darwin::NetworkReset;
  case ECONNABORTED:
    return darwin::ConnectionAborted;
  case ECONNRESET:
    return darwin::ConnectionReset;
  case ENOBUFS:
    return darwin::NoBufferSpace;
  case EISCONN:
    return darwin::AlreadyConnected;
  case ENOTCONN:
    return darwin::NotConnected;
  case ESHUTDOWN:
    return darwin::SocketShutDown;
  case ETOOMANYREFS:
    return darwin::TooManyReferences;
  case ETIMEDOUT:
    return darwin::TimedOut;
  case ECONNREFUSED:
    return darwin::ConnectionRefused;
  case EHOSTDOWN:
    return darwin::HostDown;
  case EHOSTUNREACH:
    return darwin::HostUnreachable;
  case EALREADY:
    return darwin::AlreadyInProgress;
  case EINPROGRESS:
    return darwin::InProgress;
  case ESTALE:
    return darwin::StaleHandle;
  case EDQUOT:
    return darwin::QuotaExceeded;
  case ECANCELED:
    return darwin::Canceled;
  case EOWNERDEAD:
    return darwin::OwnerDied;
  case ENOTRECOVERABLE:
    return darwin::NotRecoverable;
  }
#elif !defined(__APPLE__)
  switch (error) {
  case ENAMETOOLONG:
    return darwin::NameTooLong;
  case ELOOP:
    return darwin::TooManySymbolicLinks;
  case EOVERFLOW:
    return darwin::ValueTooLarge;
  case ENOTEMPTY:
    return darwin::NotEmpty;
  }
#endif
  return error;
}

inline int processError(int error) {
#ifndef __APPLE__
  if (error == EAGAIN)
    return darwin::WouldBlock;

  if (error == EOPNOTSUPP)
    return darwin::NotSupported;
#endif
  return error ? fileError(error) : darwin::InvalidArgument;
}

// Darwin open flags to the flags of the host. The guest sees CLOEXEC through
// its own flag (Syscalls::cloexec), and the host descriptor always has it.
inline int hostOpenFlags(uint64_t f) {
  int hf = (int)(f & 3); // O_RDONLY, O_WRONLY, O_RDWR

  if (f & darwin::EventOnly)
    hf = O_RDONLY;

  if (f & darwin::Append)
    hf |= O_APPEND;

  if (f & darwin::Create)
    hf |= O_CREAT;

  if (f & darwin::Truncate)
    hf |= O_TRUNC;

  if (f & darwin::Exclusive)
    hf |= O_EXCL;

  if (f & darwin::NonBlock)
    hf |= O_NONBLOCK;

  if (f & (darwin::NoFollow | darwin::NoFollowAny))
    hf |= O_NOFOLLOW;

  if (f & darwin::Directory)
    hf |= O_DIRECTORY;

  if (f & darwin::NoCtty)
    hf |= O_NOCTTY;

  if (f & darwin::Async)
    hf |= O_ASYNC;

  if (f & darwin::Sync)
    hf |= O_SYNC;

  if ((f & darwin::DataSync) && !(f & darwin::Sync))
    hf |= O_DSYNC;

  return hf;
}

// The status flags that fcntl(F_GETFL) reports, as Darwin values.
inline int darwinStatusFlags(int hf) {
  int f = hf & O_ACCMODE;

  if (hf & O_APPEND)
    f |= darwin::Append;

  if (hf & O_NONBLOCK)
    f |= darwin::NonBlock;

  if (hf & O_ASYNC)
    f |= darwin::Async;

  return f;
}

// The flags of F_SETFL: the host does not change any others.
inline int hostStatusFlags(int f) {
  int hf = 0;

  if (f & darwin::Append)
    hf |= O_APPEND;

  if (f & darwin::NonBlock)
    hf |= O_NONBLOCK;

  if (f & darwin::Async)
    hf |= O_ASYNC;

  return hf;
}

// A Darwin dev_t has 8 bits of major and 24 bits of minor.
inline int64_t darwinDevice(uint64_t host) {
#ifdef __linux__
  return (int64_t)(((uint64_t)major(host) << 24) | (minor(host) & 0xffffff));
#else
  return (int64_t)(host & 0xffffffff);
#endif
}

// The device number of a character device as Darwin reports it in st_rdev: the
// devices that have a fixed number there and the terminals. Other devices keep
// the number of the host.
inline int64_t darwinRdev(uint64_t host, uint32_t mode) {
#ifdef __FreeBSD__
  // st_rdev of a file that is no device is NODEV there, and 0 on Darwin.
  if (!S_ISCHR(mode) && !S_ISBLK(mode))
    return 0;
#endif
#ifdef __linux__
  if ((mode & S_IFMT) == S_IFCHR) {
    unsigned ma = major(host), mi = minor(host);
    int dma = -1, dmi = 0;

    if (ma == 1 && mi == 3) // /dev/null
      dma = 3, dmi = 2;
    else if (ma == 1 && mi == 5) // /dev/zero
      dma = 3, dmi = 3;
    else if (ma == 1 && mi == 8) // /dev/random
      dma = 14, dmi = 0;
    else if (ma == 1 && mi == 9) // /dev/urandom
      dma = 14, dmi = 1;
    else if (ma == 5 && mi == 0) // /dev/tty
      dma = 2, dmi = 0;
    else if (ma == 5 && mi == 1) // /dev/console
      dma = 0, dmi = 0;
    else if (ma == 5 && mi == 2) // /dev/ptmx
      dma = 15, dmi = 0;
    else if (ma >= 136 && ma <= 143) // /dev/pts/N, the ttysNNN of Darwin
      dma = 4, dmi = (int)((ma - 136) * 256 + mi);

    if (dma >= 0)
      return ((int64_t)dma << 24) | dmi;
  }
#endif
  return darwinDevice(host);
}

// Defined in files-at.cpp. hostStat fills 20 words: dev, ino, mode, nlink, uid,
// gid, rdev, size, atime, mtime, ctime and birthtime (seconds, then
// nanoseconds), blksize, blocks, flags, gen. A null PATH means the descriptor
// DIRFD. Both return 0 or a host errno.
int hostStat(int dirfd, const char *path, bool nofollow, int64_t *v);
int hostDescriptorPath(int fd, std::string &path);
