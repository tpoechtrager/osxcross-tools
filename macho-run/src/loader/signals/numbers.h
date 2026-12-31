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

#ifndef OSXCROSS_MACHO_RUN_SIGNALS_NUMBERS_H
#define OSXCROSS_MACHO_RUN_SIGNALS_NUMBERS_H

// Darwin's signal numbers and flags. Signals::toHost and fromHost, in
// numbers.cpp, translate the numbers.

#include <cstdint>

namespace signums {

// Darwin's numbers (sys/signal.h of the SDK).
enum DarwinSignal {
  D_HUP = 1,
  D_INT,
  D_QUIT,
  D_ILL,
  D_TRAP,
  D_ABRT,
  D_EMT,
  D_FPE,
  D_KILL,
  D_BUS,
  D_SEGV,
  D_SYS,
  D_PIPE,
  D_ALRM,
  D_TERM,
  D_URG,
  D_STOP,
  D_TSTP,
  D_CONT,
  D_CHLD,
  D_TTIN,
  D_TTOU,
  D_IO,
  D_XCPU,
  D_XFSZ,
  D_VTALRM,
  D_PROF,
  D_WINCH,
  D_INFO,
  D_USR1,
  D_USR2
};

enum {
  D_SA_ONSTACK = 1,
  D_SA_RESTART = 2,
  D_SA_RESETHAND = 4,
  D_SA_NOCLDSTOP = 8,
  D_SA_NODEFER = 16,
  D_SA_NOCLDWAIT = 32,
  D_SA_SIGINFO = 64
};
enum { D_SS_ONSTACK = 1, D_SS_DISABLE = 4, D_MINSIGSTKSZ = 32768 };

const uint32_t Unblockable = 1u << (D_KILL - 1) | 1u << (D_STOP - 1);

inline uint32_t bit(int sig) { return 1u << (sig - 1); }

// -NET_RETRY of a network call: the runtime repeats the call.
const int64_t Retry = 0x4000;

// Signals from the host that reach a handler of the program. SIGALRM is the
// time limit of the loader; the faults and SIGABRT of the loader are its own.
bool forwarded(int sig);
// Whether the default action of a signal ends or stops the program.
bool acts(int sig);

} // namespace signums

#endif // OSXCROSS_MACHO_RUN_SIGNALS_NUMBERS_H
