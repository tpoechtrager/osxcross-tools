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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_HOST_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_HOST_H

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
  NON_BLOCK = 0x4,
  APPEND = 0x8,
  SHARED_LOCK = 0x10,
  EXCLUSIVE_LOCK = 0x20,
  ASYNC = 0x40,
  SYNC = 0x80,
  NO_FOLLOW = 0x100,
  CREATE = 0x200,
  TRUNCATE = 0x400,
  EXCLUSIVE = 0x800,
  EVENT_ONLY = 0x8000,
  NO_CTTY = 0x20000,
  DIRECTORY = 0x100000,
  SYMLINK = 0x200000,
  DATA_SYNC = 0x400000,
  CLOSE_ON_EXEC = 0x1000000,
  NO_FOLLOW_ANY = 0x20000000
};

// Flags of the *at functions (sys/fcntl.h of Darwin). AT_FDCWD is -2.
enum AtFlag {
  EACCESS = 0x10,
  SYMLINK_NO_FOLLOW = 0x20,
  SYMLINK_FOLLOW = 0x40,
  REMOVE_DIR = 0x80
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
    return darwin::WOULD_BLOCK;
  case EDEADLK:
    return darwin::DEADLOCK;
  case ENAMETOOLONG:
    return darwin::NAME_TOO_LONG;
  case ENOLCK:
    return darwin::NO_LOCKS;
  case ENOSYS:
    return darwin::NOT_IMPLEMENTED;
  case ENOTEMPTY:
    return darwin::NOT_EMPTY;
  case ELOOP:
    return darwin::TOO_MANY_SYMBOLIC_LINKS;
  case ENOMSG:
    return darwin::NO_MESSAGE;
  case EIDRM:
    return darwin::IDENTIFIER_REMOVED;
  case ENOSTR:
    return darwin::NOT_STREAM;
  case ENODATA:
    return darwin::NO_DATA_AVAILABLE;
  case ETIME:
    return darwin::STREAM_TIMEOUT;
  case ENOSR:
    return darwin::NO_STREAM_RESOURCES;
  case EREMOTE:
    return darwin::TOO_MANY_REMOTE_LEVELS;
  case ENOLINK:
    return darwin::NO_LINK;
  case EPROTO:
    return darwin::PROTOCOL_ERROR;
  case EMULTIHOP:
    return darwin::MULTIHOP;
  case EBADMSG:
    return darwin::BAD_MESSAGE;
  case EOVERFLOW:
    return darwin::VALUE_TOO_LARGE;
  case EILSEQ:
    return darwin::ILLEGAL_SEQUENCE;
  case EUSERS:
    return darwin::TOO_MANY_USERS;
  case ENOTSOCK:
    return darwin::NOT_SOCKET;
  case EDESTADDRREQ:
    return darwin::NO_DESTINATION_ADDRESS;
  case EMSGSIZE:
    return darwin::MESSAGE_TOO_LONG;
  case EPROTOTYPE:
    return darwin::WRONG_PROTOCOL_TYPE;
  case ENOPROTOOPT:
    return darwin::NO_PROTOCOL_OPTION;
  case EPROTONOSUPPORT:
    return darwin::PROTOCOL_NOT_SUPPORTED;
  case ESOCKTNOSUPPORT:
    return darwin::SOCKET_TYPE_NOT_SUPPORTED;
  case EOPNOTSUPP: // also ENOTSUP
    return darwin::NOT_SUPPORTED;
  case EPFNOSUPPORT:
    return darwin::PROTOCOL_FAMILY_NOT_SUPPORTED;
  case EAFNOSUPPORT:
    return darwin::ADDRESS_FAMILY_NOT_SUPPORTED;
  case EADDRINUSE:
    return darwin::ADDRESS_IN_USE;
  case EADDRNOTAVAIL:
    return darwin::ADDRESS_NOT_AVAILABLE;
  case ENETDOWN:
    return darwin::NETWORK_DOWN;
  case ENETUNREACH:
    return darwin::NETWORK_UNREACHABLE;
  case ENETRESET:
    return darwin::NETWORK_RESET;
  case ECONNABORTED:
    return darwin::CONNECTION_ABORTED;
  case ECONNRESET:
    return darwin::CONNECTION_RESET;
  case ENOBUFS:
    return darwin::NO_BUFFER_SPACE;
  case EISCONN:
    return darwin::ALREADY_CONNECTED;
  case ENOTCONN:
    return darwin::NOT_CONNECTED;
  case ESHUTDOWN:
    return darwin::SOCKET_SHUT_DOWN;
  case ETOOMANYREFS:
    return darwin::TOO_MANY_REFERENCES;
  case ETIMEDOUT:
    return darwin::TIMED_OUT;
  case ECONNREFUSED:
    return darwin::CONNECTION_REFUSED;
  case EHOSTDOWN:
    return darwin::HOST_DOWN;
  case EHOSTUNREACH:
    return darwin::HOST_UNREACHABLE;
  case EALREADY:
    return darwin::ALREADY_IN_PROGRESS;
  case EINPROGRESS:
    return darwin::IN_PROGRESS;
  case ESTALE:
    return darwin::STALE_HANDLE;
  case EDQUOT:
    return darwin::QUOTA_EXCEEDED;
  case ECANCELED:
    return darwin::CANCELED;
  case EOWNERDEAD:
    return darwin::OWNER_DIED;
  case ENOTRECOVERABLE:
    return darwin::NOT_RECOVERABLE;
  }
#elif !defined(__APPLE__)
  switch (error) {
  case ENAMETOOLONG:
    return darwin::NAME_TOO_LONG;
  case ELOOP:
    return darwin::TOO_MANY_SYMBOLIC_LINKS;
  case EOVERFLOW:
    return darwin::VALUE_TOO_LARGE;
  case ENOTEMPTY:
    return darwin::NOT_EMPTY;
  }
#endif
  return error;
}

inline int processError(int error) {
#ifndef __APPLE__
  if (error == EAGAIN)
    return darwin::WOULD_BLOCK;

  if (error == EOPNOTSUPP)
    return darwin::NOT_SUPPORTED;
#endif
  return error ? fileError(error) : darwin::INVALID_ARGUMENT;
}

// Darwin open flags to the flags of the host. The guest sees CLOEXEC through
// its own flag (Syscalls::cloexec), and the host descriptor always has it.
inline int hostOpenFlags(uint64_t f) {
  int hf = (int)(f & 3); // O_RDONLY, O_WRONLY, O_RDWR

  if (f & darwin::EVENT_ONLY)
    hf = O_RDONLY;

  if (f & darwin::APPEND)
    hf |= O_APPEND;

  if (f & darwin::CREATE)
    hf |= O_CREAT;

  if (f & darwin::TRUNCATE)
    hf |= O_TRUNC;

  if (f & darwin::EXCLUSIVE)
    hf |= O_EXCL;

  if (f & darwin::NON_BLOCK)
    hf |= O_NONBLOCK;

  if (f & (darwin::NO_FOLLOW | darwin::NO_FOLLOW_ANY))
    hf |= O_NOFOLLOW;

  if (f & darwin::DIRECTORY)
    hf |= O_DIRECTORY;

  if (f & darwin::NO_CTTY)
    hf |= O_NOCTTY;

  if (f & darwin::ASYNC)
    hf |= O_ASYNC;

  if (f & darwin::SYNC)
    hf |= O_SYNC;

  if ((f & darwin::DATA_SYNC) && !(f & darwin::SYNC))
    hf |= O_DSYNC;

  return hf;
}

// The status flags that fcntl(F_GETFL) reports, as Darwin values.
inline int darwinStatusFlags(int hf) {
  int f = hf & O_ACCMODE;

  if (hf & O_APPEND)
    f |= darwin::APPEND;

  if (hf & O_NONBLOCK)
    f |= darwin::NON_BLOCK;

  if (hf & O_ASYNC)
    f |= darwin::ASYNC;

  return f;
}

// The flags of F_SETFL: the host does not change any others.
inline int hostStatusFlags(int f) {
  int hf = 0;

  if (f & darwin::APPEND)
    hf |= O_APPEND;

  if (f & darwin::NON_BLOCK)
    hf |= O_NONBLOCK;

  if (f & darwin::ASYNC)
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

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_HOST_H
