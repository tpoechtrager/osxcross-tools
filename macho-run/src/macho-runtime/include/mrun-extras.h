/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The call mrun_extras(op, block) of the loader (src/loader/syscalls/extras.cpp): extended attributes and
   terminals of the host. BLOCK holds eight 64-bit words, the arguments widened (pointers too). The result is a value,
   or -errno of Darwin. */
#pragma once
#include <stdint.h>

enum {
  EXTRAS_GETXATTR = 0, /* path, name, buffer, size, options (XATTR_NOFOLLOW), fd (-1: use the path) */
  EXTRAS_SETXATTR = 1, /* path, name, value, size, flags (XATTR_CREATE, XATTR_REPLACE, XATTR_NOFOLLOW), fd */
  EXTRAS_REMOVEXATTR = 2, /* path, name, options, fd */
  EXTRAS_LISTXATTR = 3, /* path, buffer, size, options, fd */
  EXTRAS_PTY_GRANT = 4, /* fd of the master */
  EXTRAS_PTY_UNLOCK = 5, /* fd of the master */
  EXTRAS_PTY_NAME = 6, /* fd of the master, buffer, size */
  EXTRAS_TERM_GET = 7, /* fd, struct mrun_termios */
  EXTRAS_TERM_SET = 8, /* fd, action (TCSANOW, TCSADRAIN, TCSAFLUSH), struct mrun_termios */
  EXTRAS_WINSIZE_SET = 9, /* fd, rows, columns */
  EXTRAS_FORK_COPIES = 11, /* always 1: fork copies the process (asked by older static programs) */
  EXTRAS_PROC_ARGS = 12, /* buffer, size: argc (4 bytes), the path of the program, the arguments and the environment of this program, as KERN_PROCARGS2; the size needed */
  EXTRAS_TERM_CTTY = 13, /* fd: make it the controlling terminal of this process (TIOCSCTTY) */
  EXTRAS_PGRP_GET = 14, /* fd: tcgetpgrp */
  EXTRAS_PGRP_SET = 15, /* fd, pgrp: tcsetpgrp */
  EXTRAS_TERM_CTL = 10, /* fd, kind (EXTRAS_TC_*), argument: tcflush, tcdrain, tcflow and tcsendbreak with Darwin's values */
  EXTRAS_PEERCRED = 32 /* fd of a connected local socket, two uint32_t for the effective uid and gid of the peer */
};

/* A struct termios of Darwin with every member widened to 64 bits (the flags and speeds are unsigned long there, 4 or
   8 bytes). */
enum { EXTRAS_TC_FLUSH = 0, EXTRAS_TC_DRAIN = 1, EXTRAS_TC_FLOW = 2, EXTRAS_TC_BREAK = 3 };

struct mrun_termios {
  uint64_t iflag, oflag, cflag, lflag;
  uint8_t cc[20];
  uint64_t ispeed, ospeed;
};

extern long mrun_extras(long op, void* block);
