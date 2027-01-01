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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_FILES_DESCRIPTOR_CALLS_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_FILES_DESCRIPTOR_CALLS_H

// The system calls that open, close, copy and use descriptors: open, close,
// read, write, lseek, dup2 and pipe. The table of the program's descriptors is
// in descriptors.h. Calls on paths and fcntl are in file-at.cpp and fcntl.cpp,
// the calls of sockets in syscalls/network/.

#include "signals/signals.h"
#include <cstdint>
#include <sys/types.h>

class Descriptors;
class Kqueues;
class Machine;
class Syscalls;

// Every method that serves a call returns what the program gets: a value of 0
// or more, or -errno with the number of Darwin. None of them sets a register.
//
// Syscalls owns the one object. The callers hold the lock of the loader, and
// a call that waits releases it meanwhile. With green threads, such a call can
// throw Syscalls::Deferred and start again on a worker, so it changes nothing
// before it waits.
class DescriptorCalls {
public:
  DescriptorCalls(Machine &machine, Syscalls &calls, Descriptors &descriptors,
                  Kqueues &kqueues)
      : machine(machine), calls(calls), descriptors(descriptors),
        kqueues(kqueues) {}

  // open(path, flags, mode). A failure is -errno with 'errorNumber', else -1.
  int64_t open(uint64_t pathAddress, uint64_t flags, uint64_t mode,
               bool errorNumber);

  // The open of openat(2) too: 'path' is relative to the host descriptor
  // 'dirfd' or AT_FDCWD, 'flags' and 'mode' are those of Darwin. Returns the
  // new descriptor, already in the table, or a negative number: -errno of the
  // HOST if the open or the lock failed, or what a signal that ended the wait
  // makes the call return.
  int openHost(int dirfd, const char *path, uint64_t flags, uint64_t mode);

  // close(fd). The standard descriptors can be closed like any other.
  int64_t close(int fd);

  // read(fd, buffer, count), or with 'vectored' readv(fd, iov, count).
  int64_t read(int fd, uint64_t buffer, uint64_t count, bool vectored);

  // write(fd, buffer, count), or with 'vectored' writev(fd, iov, count). A
  // write to a pipe or socket with no reader raises SIGPIPE for the program.
  int64_t write(int fd, uint64_t buffer, uint64_t count, bool vectored);

  // lseek(fd, offset, whence). 'second' to 'fourth' are the argument registers
  // after that of 'fd': on 64 bits offset and whence, on 32 bits whence and the
  // two halves of the offset, the lower one first.
  int64_t seek(int fd, uint64_t second, uint64_t third, uint64_t fourth);

  // dup2(from, to). The program also uses it to redirect descriptors before
  // exec.
  int64_t dup2(int from, int to);

  // pipe(int[2]): stores the two descriptors at 'address'.
  int64_t pipe(uint64_t address);

private:
  Machine &machine;
  Syscalls &calls;
  Descriptors &descriptors;
  Kqueues &kqueues;

  // The open in the host, without the lock flags of Darwin. 'hostFlags' are
  // those of the host. Returns a descriptor with FD_CLOEXEC, not yet in the
  // table, or a negative number as openHost() does.
  int openFile(int dirfd, const char *path, int hostFlags, uint64_t mode,
               bool locks);

  // openFile() for a file that is to be locked and emptied, with O_CREAT.
  // 'created' says whether the call has made the file.
  int openToCut(int dirfd, const char *path, int hostFlags, uint64_t mode,
                bool &created);

  // Takes the flock of O_SHLOCK or O_EXLOCK on the descriptor that was just
  // opened. With 'cut', then empties the file (O_TRUNC, which the open has not
  // had). Returns 0, or closes 'fd' and returns what openHost() returns.
  int lockOpened(int fd, int hostFlags, uint64_t flags, bool cut);

  // The errno of the host if the file 'st' of 'fd' cannot be emptied, which has
  // to be known before the wait for the lock, or 0.
  int mayNotCut(int fd, int hostFlags, const struct stat &st);

  // Empties the locked file of 'fd'. Returns 0 or the errno of the host.
  int cutLocked(int fd, int hostFlags);

  // What write() returns after the host call, which returned 'n' and left its
  // errno: raises SIGPIPE and tells the kqueues of data.
  int64_t finishWrite(int fd, ssize_t n, bool socket, bool noWait,
                      const Signals::FdWait &closable);
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_FILES_DESCRIPTOR_CALLS_H
