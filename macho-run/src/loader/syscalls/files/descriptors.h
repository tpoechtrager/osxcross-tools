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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_FILES_DESCRIPTORS_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_FILES_DESCRIPTORS_H

// Which file descriptors are the program's, and what Darwin keeps for them
// that the host does not. The class does not open, close or copy descriptors:
// the system calls do that and then tell it (descriptor-calls.cpp and others).
// See "Descriptors" in docs/development/loader/processes.md.

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <vector>

// The program and the loader share one table of descriptors in the host: a
// descriptor of the program has the same number there. This class knows which
// numbers the program has opened, so that it cannot use the descriptors of the
// loader (see support/own-descriptors.h).
//
// The standard descriptors 0 to 2 are the program's from the start and are
// normally not in the table. The program may close them and may open something
// else under their numbers.
//
// Syscalls owns the one object. It has no lock of its own: its callers hold the
// lock of the loader.
class Descriptors {
public:
  // What getattrlistbulk has read of a directory (FileOp READ_DIR).
  struct Listing {
    std::vector<uint8_t> packed; // the entries
    // the offset of the record that the last call started with
    size_t last = 0;
  };

  // ---- May the program use this number? ----
  //
  // These are four different questions. They differ for negative numbers and
  // for the standard descriptors, so a call has to use the one that fits.

  // Whether 'fd' is the loader's: above 2 and not opened by the program, or a
  // standard one that is reserved (see reserve()). A call that gets such a
  // number fails with EBADF. A negative number is not the loader's: it goes on
  // to the host, which refuses it.
  bool belongsToLoader(int64_t fd) const;

  // Whether the program may use 'fd': a standard descriptor or one that it
  // opened. Unlike belongsToLoader(), false for a negative number. A standard
  // descriptor counts even when the program has closed it, but not while it is
  // reserved.
  bool mayBeUsed(int64_t fd) const;

  // Whether 'fd' is a descriptor of the program that is open. Asks the host
  // whether a standard descriptor is still open.
  bool isOpen(int fd) const;

  // Whether the program opened 'fd' and it is not below 3: false for the
  // standard descriptors.
  bool openedByProgram(int fd) const;

  // The directory descriptor 'fd' of an *at call for the host: AT_FDCWD of
  // Darwin becomes that of the host. False for a number that is negative or the
  // loader's (EBADF).
  bool hostDirectory(int64_t fd, int &out) const;

  // The numbers in the table, for going through all of them.
  const std::set<int> &opened() const { return files; }

  // ---- Descriptors come and go ----

  // The program got the new descriptor 'fd', which the host has with
  // FD_CLOEXEC. 'closeOnExec' is the flag that the program asked for.
  void add(int fd, bool closeOnExec);

  // Adds 'fd' if it is above 2 and sets FD_CLOEXEC on it in the host. A
  // standard descriptor stays as it is. The flag of the program is not changed.
  void addAboveStandard(int fd);

  // 'fd' was closed: forgets everything about it.
  void closed(int fd);

  // Takes 'fd' out of the table and forgets its close-on-exec flag. What is
  // noted for it as a socket or a directory stays; closed() drops that too.
  void remove(int fd);

  // fcntl(F_DUPFD) has copied 'from' to 'to', which was free. The copy is the
  // same socket with the same options. 'closeOnExec' is its own flag. A copy
  // below 3 does not go into the table and loses FD_CLOEXEC in the host.
  void duplicatedByFcntl(int from, int to, bool closeOnExec);

  // dup2(from, to) has succeeded, 'to' may have been open. The copy is the same
  // socket with the same options and has no close-on-exec flag. If 'from' and
  // 'to' are equal, the flags stay.
  void duplicatedByDup2(int from, int to);

  // ---- Numbers that are not yet the program's ----

  // open() with O_SHLOCK or O_EXLOCK waits for the lock with the file open in
  // the host. Until the call is done, the number is reserved: it is not open
  // for the program, and dup2() onto it waits, as on Darwin.
  void reserve(int fd) { reserved.insert(fd); }
  void release(int fd) { reserved.erase(fd); }
  bool isReserved(int fd) const { return reserved.count(fd); }

  // The child of a fork has no thread that finishes these calls. Returns the
  // numbers, which the caller closes.
  std::set<int> takeReserved() {
    std::set<int> taken;
    taken.swap(reserved);
    return taken;
  }

  // ---- FD_CLOEXEC ----
  //
  // In the host, every descriptor above 2 has FD_CLOEXEC, so that none of the
  // loader leaks into another program. The flag that the program sees is kept
  // here and applied when it starts a program.

  // The flag of the program, not that of the host.
  bool closesOnExec(int fd) const;
  void setCloseOnExec(int fd, bool on);

  // At the start of the loader: takes into the table the host descriptors
  // above 2 that are open without FD_CLOEXEC, and notes which standard
  // descriptors are sockets.
  void adoptInherited();

  // Gives the host descriptors the program's FD_CLOEXEC state for an execve
  // ('on'), or takes it back (off).
  void inheritForExec(bool on);

  // ---- Sockets ----

  // Notes that 'fd' is a socket, whose errors the calls translate differently.
  bool isSocket(int fd) const;
  void markSocket(int fd);

  // The option and the shut sides below belong to the socket, as on Darwin:
  // all copies of a descriptor that the calls of this process make share them.
  // Copies in other processes (fork, SCM_RIGHTS, exec) do not.

  // SO_NOSIGPIPE, an option of Darwin that Linux does not have. The loader
  // ignores SIGPIPE in the host and raises it for the program itself, unless
  // the socket has this option.
  bool hasNoSigpipe(int fd) const;
  void setNoSigpipe(int fd, bool on);

  // The sides that shutdown() was called on: 1 the read side, 2 the write
  // side, added up. Darwin refuses to shut a side again, Linux accepts it.
  int shutSidesOf(int fd) const;
  void setShutSides(int fd, int sides);

  // ---- Directories ----

  // The listing of 'fd', or null. It stays until closed(fd) or dup2 onto 'fd'.
  Listing *listing(int fd);

  // The listing of 'fd', an empty one if it has none yet.
  Listing &addListing(int fd);

private:
  // The table: the numbers that the program opened or got from another
  // program.
  std::set<int> files;

  std::set<int> reserved; // see reserve()

  // What Darwin keeps for a descriptor, by its number. These can have entries
  // for standard descriptors, which 'files' normally has not.

  // those with FD_CLOEXEC for the program
  std::set<int> cloexec;
  std::set<int> sockets;
  // of sockets with SO_NOSIGPIPE or a shut side, and of copies
  struct SocketState {
    bool noSigpipe = false;
    int shutSides = 0; // 1 read side, 2 write side
  };
  std::map<int, std::shared_ptr<SocketState>> socketStates;
  // of getattrlistbulk; the offset of the descriptor is the position in it
  std::map<int, Listing> listings;

  // Makes what is noted for 'to' as a socket the same as for 'from', which
  // from then on it shares.
  void copySocketNotes(int from, int to);

  // The state of the socket 'fd', a new one if it has none.
  std::shared_ptr<SocketState> &socketState(int fd);
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_FILES_DESCRIPTORS_H
