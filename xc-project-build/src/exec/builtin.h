/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


#ifndef OSXCROSS_XC_PROJECT_BUILD_EXEC_BUILTIN_H
#define OSXCROSS_XC_PROJECT_BUILD_EXEC_BUILTIN_H

// The steps of a build plan that xc-project-build does itself. Xcode runs the
// "builtin-" commands of its log in its own process, and so do these
// steps here. The MkDir, SymLink and Touch steps are also done here,
// although the log shows programs for them: /bin/ln -sfh is not a command
// of GNU ln.

#include <string>

#include "plan/plan.h"
#include "settings/table.h"

namespace exec {

// True if xc-project-build does the step itself: a step that writes a file
// (WriteAuxiliaryFile), a "builtin-" command, MkDir, SymLink and Touch.
bool isBuiltin(const plan::Step &step);

// Does a step for which isBuiltin() is true. table holds the settings of
// the target of the step. False with a message on failure.
bool runBuiltin(const plan::Step &step, const settings::Table &table,
                std::string &error);

// The text of a .strings file in an encoding, as builtin-copyStrings
// writes it: UTF-16 (little-endian, with a byte order mark), UTF-16LE,
// UTF-16BE, UTF-8, or binary or xml1 for a property list. The input is UTF-8
// or UTF-16 with a byte order mark. False with a message for input that is
// not valid text or, for binary and xml1, not a property list, and for
// another encoding.
bool convertStrings(const std::string &input, const std::string &encoding,
                    std::string &output, std::string &error);

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_BUILTIN_H
