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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_FILES_HOST_STAT_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_FILES_HOST_STAT_H

// The complete struct stat of a host file and the path of a host descriptor.

#include <cstdint>
#include <string>

// struct stat of Darwin from a file of the host, and the path of a descriptor
// (host-stat.cpp). hostStat fills 20 words: dev, ino, mode, nlink, uid,
// gid, rdev, size, atime, mtime, ctime and birthtime (seconds, then
// nanoseconds), blksize, blocks, flags, gen. A null 'path' means the descriptor
// 'dirfd'. Both return 0 or a host errno.
int hostStat(int dirfd, const char *path, bool nofollow, int64_t *v);
int hostDescriptorPath(int fd, std::string &path);

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_FILES_HOST_STAT_H
