/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#ifndef OSXCROSS_NOTARYTOOL_PROGRAM_COMMANDS_H
#define OSXCROSS_NOTARYTOOL_PROGRAM_COMMANDS_H

// The commands that contact Apple's notary service.

#include <ostream>

#include "program/options.h"
#include "service/clock.h"

namespace program {

// Runs options.command and returns the exit status: 0, 1 after an error, or
// ExitUsage. 'isTerminal' is about 'out'. Errors, notes and the lines of
// --verbose go to 'err'.
int runServiceCommand(const Options &options, service::Clock &clock,
                      bool isTerminal, std::ostream &out,
                      std::ostream &err);

// For wrong arguments, as Apple's notarytool has it (EX_USAGE).
constexpr int ExitUsage = 64;

} // namespace program

#endif // OSXCROSS_NOTARYTOOL_PROGRAM_COMMANDS_H
