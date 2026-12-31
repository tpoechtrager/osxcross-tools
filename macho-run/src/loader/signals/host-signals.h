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

#ifndef OSXCROSS_MACHO_RUN_SIGNALS_HOST_SIGNALS_H
#define OSXCROSS_MACHO_RUN_SIGNALS_HOST_SIGNALS_H

// What the handlers of the loader share with the rest of Signals.

#include <csignal>

class Signals;

namespace hostsignals {

// for the handler of host signals
extern Signals *instance;
// A host signal arrived in this thread since its host call began: the call may
// have come back short.
extern thread_local volatile sig_atomic_t signalInCall;
// the handler of the host signal that interrupts a blocking host call
void onInterrupt(int);

} // namespace hostsignals

#endif // OSXCROSS_MACHO_RUN_SIGNALS_HOST_SIGNALS_H
