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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_ACTOOL_COMPILE_PROBLEMS_H
#define OSXCROSS_ACTOOL_COMPILE_PROBLEMS_H

// What the problems of the catalog reader mean for a run: a message, and a
// set or an entry that is left out.

#include <vector>

#include "compile/context.h"

namespace compile {

struct SetState {
  bool omitted = false;
  std::vector<size_t> omittedEntries;
  unsigned unassignedFiles = 0;
};

// Whether a set is compiled at all. Of the app icon sets only the one that
// --app-icon names is.
bool isCompiledSet(const Context &context, const resources::CatalogSet &set);

// One state for each set of 'contents'.
std::vector<SetState>
handleProblems(Context &context, const resources::CatalogContents &contents);

} // namespace compile

#endif // OSXCROSS_ACTOOL_COMPILE_PROBLEMS_H
