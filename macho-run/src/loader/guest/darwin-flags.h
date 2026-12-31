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

#ifndef OSXCROSS_MACHO_RUN_GUEST_DARWIN_FLAGS_H
#define OSXCROSS_MACHO_RUN_GUEST_DARWIN_FLAGS_H

// The flags of open, the *at calls and fcntl as Darwin numbers them, and their
// translation to and from those of the host.

#include <cstdint>
#include <fcntl.h>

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

// Darwin open flags to the flags of the host. The program sees CLOEXEC
// through its own flag (Descriptors), and the host descriptor always has it.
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

#endif // OSXCROSS_MACHO_RUN_GUEST_DARWIN_FLAGS_H
