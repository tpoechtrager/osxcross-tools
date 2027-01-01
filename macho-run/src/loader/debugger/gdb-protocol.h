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

#ifndef OSXCROSS_MACHO_RUN_DEBUGGER_GDB_PROTOCOL_H
#define OSXCROSS_MACHO_RUN_DEBUGGER_GDB_PROTOCOL_H

// The text of the GDB remote serial protocol: hex digits and thread ids.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace gdbproto {

std::string toHex(const void *p, size_t n);
int hexDigit(char c);
bool fromHex(const std::string &s, std::vector<uint8_t> &out);
// A hex number at 'pos'; 'pos' moves past it. False when there is none.
bool hexNum(const std::string &s, size_t &pos, uint64_t &v);
// A thread id of the protocol: hex, 0 (any) or -1 (all), both 0 here. False
// when 's' is none of these.
bool threadArg(const std::string &s, uint64_t &id);
bool startsWith(const std::string &s, const char *p);

} // namespace gdbproto

#endif // OSXCROSS_MACHO_RUN_DEBUGGER_GDB_PROTOCOL_H
