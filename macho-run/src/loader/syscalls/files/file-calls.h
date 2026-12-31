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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_FILES_FILE_CALLS_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_FILES_FILE_CALLS_H

// The calls on paths, files and directories that the runtime sends in blocks:
// FILE_INFO, FILE_OP and RENAME_FLAGS.

#include <cstdint>

class AddressSpace;
class DescriptorCalls;
class Descriptors;
class Machine;

// Operation selectors passed by the runtime in the request block or third
// argument.
enum class FileInfo : uint64_t {
  STAT = 0,
  LSTAT = 1,
  FSTAT = 2,
  ACCESS = 3,
  REALPATH = 4,
  GET_CWD = 5,
  PREAD = 6,
  EXECUTABLE_PATH = 7,
  DESCRIPTOR_PATH = 8,
  MATH = 9,
  GMTIME = 10,
  STAT_AT = 32, // fstatat: block of dirfd, path and flags in r0
};

enum class FileOp : uint64_t {
  PREAD = 0,
  PWRITE = 1,
  FTRUNCATE = 2,
  RENAME = 3,
  CHMOD = 4,
  FCHMOD = 5,
  TRUNCATE = 6,
  UTIMENSAT = 7,
  RMDIR = 8,
  MKDIR = 9,
  MEM_AVAILABLE = 10,
  CHDIR = 11,
  LIST_DIR = 12,
  SYMLINK = 13,
  READLINK = 14,
  LINK = 15,
  READ_DIR = 16,
  ADVANCE_DIR = 17,
  PREADV = 18,
  PWRITEV = 19,
};

// Syscalls owns the one object. It keeps nothing: the callers hold the lock of
// the loader, which reading, writing and renaming drop while they wait.
class FileCalls {
public:
  FileCalls(Machine &machine, Descriptors &descriptors, DescriptorCalls &files,
            AddressSpace &space)
      : machine(machine), descriptors(descriptors), files(files), space(space) {
  }

  // FILE_INFO: the query 'r2' with its arguments 'r0' and 'r1'. Returns 0 or an
  // errno of Darwin.
  int64_t info(uint64_t r0, uint64_t r1, uint64_t r2);
  // FILE_OP with the block at 'block'. Returns 0 or an errno of Darwin.
  int64_t operation(uint64_t block);
  // renameatx_np with the block at 'block'. Returns 0 or -errno of Darwin.
  int64_t renameFlags(uint64_t block);

private:
  Machine &machine;
  Descriptors &descriptors;
  DescriptorCalls &files;
  AddressSpace &space; // of the files that are mapped

  // ---- FILE_INFO (file-info.cpp) ----

  int64_t statInfo(FileInfo query, uint64_t r0, uint64_t r1);
  int64_t accessInfo(uint64_t r0, uint64_t r1);
  int64_t pathInfo(FileInfo query, uint64_t r0, uint64_t r1);
  int64_t preadInfo(uint64_t r0, uint64_t r1);

  // ---- FILE_OP (file-operations.cpp) ----

  // Each returns 0 or an errno of Darwin. The program finds 'result' in its
  // block.
  int64_t readAt(int64_t fd, int64_t buf, int64_t count, int64_t off,
                 int64_t &result);
  int64_t writeData(int64_t fd, int64_t buf, int64_t count, int64_t off,
                    int64_t &result);
  int64_t vectorAt(bool reading, int64_t fd, int64_t buf, int64_t count,
                   int64_t off, int64_t &result);
  int64_t changeEntry(FileOp operation, int64_t fd, int64_t buf, int64_t count,
                      int64_t off);
  int64_t truncateFile(int64_t fd, int64_t off);
  int64_t truncatePath(int64_t buf, int64_t off);
  int64_t setTimes(int64_t buf, int64_t count, int64_t off);
  int64_t readLink(int64_t buf, int64_t count, int64_t off, int64_t &result);

  // ---- Directories (directories.cpp) ----

  int64_t listDirectory(int64_t fd, int64_t buf, int64_t count,
                        int64_t &result);
  int64_t readDirectory(int64_t fd, int64_t buf, int64_t count, int64_t off,
                        int64_t &result);
  int64_t advanceDirectory(int64_t fd, int64_t count, int64_t off,
                           int64_t &result);
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_FILES_FILE_CALLS_H
