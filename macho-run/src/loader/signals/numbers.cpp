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

#include "signals/numbers.h"
#include "signals/signals.h"
#include <sys/wait.h>
#include <signal.h>

using namespace signums;

namespace {
// Linux has neither SIGEMT nor SIGINFO. SIGSTKFLT, which ends a process too and
// has no Darwin number, stands for SIGEMT: a parent under the emulator sees a
// child that SIGEMT ended.
#ifndef SIGEMT
#ifdef SIGSTKFLT
#define SIGEMT SIGSTKFLT
#else
#define SIGEMT 0
#endif
#endif
#ifndef SIGINFO
#define SIGINFO 0
#endif

// Indexed by the signal number of Darwin.
// clang-format off
const int HostSignals[32] = {
    0, SIGHUP, SIGINT, SIGQUIT, SIGILL, SIGTRAP, SIGABRT, SIGEMT,
    SIGFPE, SIGKILL, SIGBUS, SIGSEGV, SIGSYS, SIGPIPE, SIGALRM, SIGTERM,
    SIGURG, SIGSTOP, SIGTSTP, SIGCONT, SIGCHLD, SIGTTIN, SIGTTOU, SIGIO,
    SIGXCPU, SIGXFSZ, SIGVTALRM, SIGPROF, SIGWINCH, SIGINFO, SIGUSR1, SIGUSR2,
};
// clang-format on
} // namespace

namespace signums {

bool forwarded(int sig) {
  switch (sig) {
  case D_HUP:
  case D_INT:
  case D_QUIT:
  case D_PIPE:
  case D_TERM:
  case D_URG:
  case D_CHLD:
  case D_IO:
  case D_XCPU:
  case D_XFSZ:
  case D_VTALRM:
  case D_PROF:
  case D_WINCH:
  case D_USR1:
  case D_USR2:
  case D_CONT:
  case D_TSTP:
  case D_TTIN:
  case D_TTOU:
    return true;
  }

  return false;
}

bool acts(int sig) {
  switch (sig) {
  case D_URG:
  case D_CONT:
  case D_CHLD:
  case D_IO:
  case D_WINCH:
  case D_INFO:
    return false;
  }

  return true;
}

} // namespace signums

int Signals::toHost(int sig) {
  return sig > 0 && sig < 32 ? HostSignals[sig] : 0;
}

int Signals::fromHost(int hs) {
  for (int i = 1; i < 32; i++)
    if (HostSignals[i] == hs)
      return i;

  return 0;
}

// The status word of wait with Darwin's signal numbers and its encoding of a
// continued child. A host signal without a Darwin number (SIGPWR, the real-time
// signals) keeps its number.
int Signals::darwinStatus(int st) {
  auto darwin = [](int hs) {
    int d = fromHost(hs);
    return d ? d : hs;
  };

  if (WIFSIGNALED(st))
    return darwin(WTERMSIG(st)) | (WCOREDUMP(st) ? 0x80 : 0);

  if (WIFSTOPPED(st))
    return darwin(WSTOPSIG(st)) << 8 | 0x7f;

  if (WIFCONTINUED(st))
    return D_CONT << 8 | 0x7f;

  return st;
}
