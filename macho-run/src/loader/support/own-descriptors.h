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

#ifndef OSXCROSS_MACHO_RUN_SUPPORT_OWN_DESCRIPTORS_H
#define OSXCROSS_MACHO_RUN_SUPPORT_OWN_DESCRIPTORS_H

// The descriptors of the loader and those of the program share the descriptor
// table of the process. The loader keeps its own at fdBase() and above, which
// the descriptor limit of the program never reaches, so that for the program
// they are closed descriptors.

#include <vector>

// Reads the descriptor limit, which is the program's, and caps it at fdBase().
// Call it before anything else.
void initFds();
// Lets poll wait for the descriptors of the loader on a macOS host. initFds()
// calls it; the child of a fork has to.
void allowPoll();
// The lowest number of a descriptor of the loader.
int fdBase();

// While one of these exists, the loader may open descriptors beyond the limit
// of the program (ulimit -n 6 must not break the loader). The limit is that of
// the process: it is raised for all threads, and the last object to go puts it
// back. A mutex protects the count; any thread may make one.
struct LoaderFdLimit {
  LoaderFdLimit();
  ~LoaderFdLimit();
  LoaderFdLimit(const LoaderFdLimit &) = delete;
  LoaderFdLimit &operator=(const LoaderFdLimit &) = delete;
};

// While one of these exists, every descriptor that the host opens gets a number
// from fdBase() on: the free ones below are taken. For functions of the host
// library that keep a descriptor open. No program code may run meanwhile.
class LowFdsTaken {
public:
  LowFdsTaken();
  ~LowFdsTaken();
  LowFdsTaken(const LowFdsTaken &) = delete;
  LowFdsTaken &operator=(const LowFdsTaken &) = delete;

private:
  LoaderFdLimit raised;
  std::vector<int> taken;
};

// FD, which a call without the loader lock has made for the program. Another
// thread may have had a LoaderFdLimit meanwhile: a descriptor beyond the limit
// of the program is closed, with -1 and EMFILE. Call it with the lock.
int programFd(int fd);

// Moves a descriptor of the loader (close-on-exec) to fdBase() or above and
// returns it. -1 stays -1 and errno. When it cannot be moved, returns 'fd' as
// it is.
int loaderFd(int fd);

// True for a path /dev/fd/N (or /proc/self/fd/N) of a descriptor that the
// program does not have, one of the loader or a closed one. Darwin gives EBADF
// for it.
bool isClosedFdPath(const char *path);

#endif // OSXCROSS_MACHO_RUN_SUPPORT_OWN_DESCRIPTORS_H
