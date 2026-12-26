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

#ifndef OSXCROSS_NOTARYTOOL_PROGRAM_PROGRAM_H
#define OSXCROSS_NOTARYTOOL_PROGRAM_PROGRAM_H

#include <ostream>
#include <string>
#include <vector>

#include "common/codesign/verify/cms.h"
#include "service/clock.h"

namespace program {

// What the tests replace.
struct Environment {
  Environment() : isAppleRoot(requirements::isAppleRoot), clock(nullptr),
        isTerminal(false) {}

  verify::RootPredicate isAppleRoot; // for certificates of their own
  service::Clock *clock;             // null: that of the system
  bool isTerminal;                   // whether 'out' is one
};

// Runs notarytool with the arguments after the program name and returns the
// exit status. For "check": 0 if nothing is wrong, 1 for errors that the check
// found, 2 for wrong arguments and files that cannot be read. For the other
// commands: 0, 1 after an error, 64 for wrong arguments.
int run(const std::vector<std::string> &args, std::ostream &out,
        std::ostream &err, const Environment &environment = Environment());

} // namespace program

#endif // OSXCROSS_NOTARYTOOL_PROGRAM_PROGRAM_H
