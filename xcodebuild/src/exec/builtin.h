/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#ifndef OSXCROSS_XCODEBUILD_EXEC_BUILTIN_H
#define OSXCROSS_XCODEBUILD_EXEC_BUILTIN_H

// The steps of a build plan that xcodebuild does itself. Xcode runs the
// "builtin-" commands of its log in its own process, and so do these
// steps here. The MkDir, SymLink and Touch steps are also done here,
// although the log shows programs for them: /bin/ln -sfh is not a command
// of GNU ln.

#include <string>

#include "plan/plan.h"
#include "settings/table.h"

namespace exec {

// True if xcodebuild does the step itself: a step that writes a file
// (WriteAuxiliaryFile), a "builtin-" command, MkDir, SymLink and Touch.
bool isBuiltin(const plan::Step &step);

// Does a step for which isBuiltin() is true. table holds the settings of
// the target of the step. False with a message on failure.
bool runBuiltin(const plan::Step &step, const settings::Table &table,
                std::string &error);

// The text of a .strings file in UTF-16 with a byte order mark, as
// builtin-copyStrings writes it. The input is UTF-8 or UTF-16 with a byte
// order mark. False with a message for input that is not valid text.
bool convertStrings(const std::string &input, std::string &output,
                    std::string &error);

} // namespace exec

#endif // OSXCROSS_XCODEBUILD_EXEC_BUILTIN_H
