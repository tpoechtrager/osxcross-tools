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

#ifndef OSXCROSS_NOTARYTOOL_PROGRAM_HELP_H
#define OSXCROSS_NOTARYTOOL_PROGRAM_HELP_H

#include <ostream>
#include <string>

namespace program {

// The usage lines of a command, or of all commands if it is empty.
void printUsage(const std::string &command, std::ostream &out);

// The usage and the text of --help.
void printHelp(const std::string &command, std::ostream &out);

} // namespace program

#endif // OSXCROSS_NOTARYTOOL_PROGRAM_HELP_H
