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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_FILES_FCNTL_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_FILES_FCNTL_H

// fcntl(2) of the program.

#include <cstdint>

class Descriptors;
class Machine;

// Serves one fcntl(fd, command, argument). Command and flag values and the
// structures are those of Darwin, and the host gets its own for them.
class FcntlCall {
public:
  // 'argument' is an integer or the address of a structure in the program.
  FcntlCall(Machine &machine, Descriptors &descriptors, int fd, int command,
            int64_t argument)
      : machine(machine), descriptors(descriptors), fd(fd), command(command),
        argument(argument) {}

  // Returns 0, or a positive error number of Darwin, or for a wait for a lock
  // that a signal ended what Machine::blockingCall returned, without its sign.
  int64_t run();

  // What fcntl returns to the program after run() returned 0.
  int64_t result() const { return value; }

private:
  Machine &machine;
  Descriptors &descriptors;
  const int fd, command;
  const int64_t argument;
  int64_t value = 0;

  // The error of the host that run() returns.
  static int64_t fail(int hostErrno);

  // F_DUPFD and F_DUPFD_CLOEXEC: 'argument' is the lowest number to use.
  int64_t duplicate();
  int64_t getStatusFlags(); // F_GETFL
  int64_t setStatusFlags(); // F_SETFL
  int64_t getOwner();       // F_GETOWN
  int64_t setOwner();       // F_SETOWN
  // F_GETLK, F_SETLK, F_SETLKW and the F_OFD_ forms of them.
  int64_t recordLock();
  // F_GETPATH: the path of the file, at most 1024 bytes with its NUL.
  int64_t getPath();
  // F_FULLFSYNC and F_BARRIERFSYNC.
  int64_t fullSync();
  // F_NOCACHE, F_RDAHEAD and others, which change nothing here.
  int64_t cacheHint();
  int64_t unknownCommand();
  // F_PREALLOCATE with the fstore_t at 'store'.
  int64_t preallocate(uint64_t store);
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_FILES_FCNTL_H
