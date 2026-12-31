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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_FILES_FILE_AT_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_FILES_FILE_AT_H

// The operations of the system call FILE_OP from 32 on. macho-runtime/
// libc/file/file-fs.c fills their request block and builds the structs of the
// SDK. The older operations are in syscalls/files.cpp.

#include <cstdint>

class DescriptorCalls;
class Descriptors;
class Machine;

// Serves one call. The request block is six 64-bit words {operation, fd, a, b,
// c, d}; what a to d hold depends on the operation. Flags, record layouts and
// error numbers are those of Darwin. The descriptors of the program are host
// descriptors, so a directory descriptor goes to the host as it is.
//
// Every method returns what the program gets for FILE_OP: 0, or a POSITIVE
// error number of Darwin. A wait that a signal ended gives what
// Machine::blockingCall returned for it, without its sign. The value of a call
// goes into the member 'result', which run() stores at block + 40, the sixth
// word of the block ('d').
class FileAt {
public:
  // 'block' is the address of the request block, 'words' a copy of it. Both
  // must live as long as the object.
  FileAt(Machine &machine, Descriptors &descriptors, DescriptorCalls &files,
         uint64_t block, const int64_t *words)
      : machine(machine), descriptors(descriptors), files(files), block(block),
        words(words) {}

  int64_t run();

private:
  Machine &machine;
  Descriptors &descriptors;
  DescriptorCalls &files;
  const uint64_t block;
  const int64_t *words;
  int64_t result = 0;

  // The host descriptor that 'path' of the program is relative to: of 'fd', or
  // AT_FDCWD for an absolute path, where 'fd' does not matter. False: EBADF.
  bool directory(int64_t fd, uint64_t path, int &out);

  // 0, or the error of errno for a host call that failed.
  int64_t check(bool ok);

  // 'path', 'toPath', 'target' and 'linkPath' are addresses of strings in the
  // program, 'fd' and 'toFd' descriptors of the program or AT_FDCWD of Darwin.
  int64_t openAt(int64_t fd, uint64_t path, uint64_t flags, uint64_t mode);
  int64_t makeDirectory(int64_t fd, uint64_t path, uint64_t mode);
  int64_t makeFifo(int64_t fd, uint64_t path, uint64_t mode);
  int64_t unlinkAt(int64_t fd, uint64_t path, int64_t flags);
  int64_t renameAt(int64_t fd, uint64_t fromPath, int64_t toFd,
                   uint64_t toPath);
  int64_t symlinkAt(uint64_t target, int64_t fd, uint64_t linkPath);
  int64_t readLinkAt(int64_t fd, uint64_t path, uint64_t buffer, int64_t size);
  int64_t linkAt(int64_t fd, uint64_t path, int64_t toFd, uint64_t toPath,
                 int64_t flags);
  // Without a path they are fchmod, fchown and futimens of 'fd'.
  int64_t changeMode(int64_t fd, uint64_t path, int64_t flags, int64_t mode);
  int64_t changeOwner(int64_t fd, uint64_t path, int64_t uid, int64_t gid,
                      int64_t flags);
  // The times are in ns since 1970; -1 is the current time, -2 leaves it.
  int64_t setTimes(int64_t fd, uint64_t path, int64_t accessed,
                   int64_t modified, int64_t flags);
  int64_t checkAccess(int64_t fd, uint64_t path, int64_t mode, int64_t flags);

  int64_t changeDirectory(int64_t fd);
  int64_t setUmask(uint64_t mask);

  // fcntl.cpp
  int64_t control(int64_t fd, int64_t command, int64_t argument);
  int64_t lockFile(int64_t fd, int64_t operation);
  // 'kind': 0 fsync, 1 fdatasync, 2 fsync that asks the drive to flush.
  int64_t syncFile(int64_t fd, int64_t kind);

  // file-system.cpp. Of 'fd', or with a negative 'fd' of 'path'. Stores the
  // record of struct statfs at 'record'.
  int64_t statFileSystem(int64_t fd, uint64_t path, uint64_t record);
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_FILES_FILE_AT_H
