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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_TERMINALS_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_TERMINALS_H

// The terminals of the host that are the program's.

#include <cstdint>

class Descriptors;
class Machine;

// Syscalls owns the one object. It keeps nothing: the callers hold the lock of
// the loader, which changing the settings drops while it waits.
class Terminals {
public:
#ifdef __linux__
  Terminals(Machine &machine, Descriptors &descriptors)
      : descriptors(descriptors), machine(machine) {}
#else
  // only the terminal calls of Linux use the machine
  Terminals(Machine &, Descriptors &descriptors) : descriptors(descriptors) {}
#endif

  // Call::TERMINAL_INFO: the window size of the terminal 'fd', or -1.
  int64_t windowSize(uint64_t fd);

#ifdef __linux__
  // The operation 'op' of Call::Extras on a terminal, with the eight words 'a'.
  // A negative result is -errno of Darwin.
  int64_t serve(uint64_t op, const uint64_t *a);
#endif

private:
  Descriptors &descriptors;

#ifdef __linux__
  Machine &machine;

  // A terminal of the program: one of its descriptors, standard ones too, that
  // is a terminal of the host.
  bool guestTerminal(int fd);
  // A pseudo terminal that the program opened.
  bool ownPty(int fd);

  // grantpt, unlockpt and ptsname
  int64_t pseudoTerminal(uint64_t op, const uint64_t *a);
  int64_t getSettings(const uint64_t *a);
  int64_t setSettings(const uint64_t *a);
  int64_t setWindowSize(const uint64_t *a);
  int64_t setControlling(const uint64_t *a);
  int64_t foregroundGroup(const uint64_t *a);
  int64_t setForegroundGroup(const uint64_t *a);
  int64_t control(const uint64_t *a);
#endif
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_TERMINALS_H
