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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_TRACE_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_TRACE_H

// What the lines of --trace show of a call (trace.cpp writes them).

#include "support/error.h"
#include <cstdint>
#include <string>

class Machine;

namespace trace {
inline std::string hex(uint64_t v) {
  return fmt("0x%llx", (unsigned long long)v);
}
inline std::string dec(int64_t v) { return fmt("%lld", (long long)v); }
} // namespace trace

// The arguments of the call 'num', from the registers before it ran.
std::string traceArguments(Machine &machine, uint64_t num, uint64_t r0,
                           uint64_t r1, uint64_t r2);

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_TRACE_H
