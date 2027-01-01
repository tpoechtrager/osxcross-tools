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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_APPKIT_SPANNING_BUTTONS_H
#define OSXCROSS_IBTOOL_APPKIT_SPANNING_BUTTONS_H

// Constraints with which Apple's ibtool can give views another size than the
// document has, the one that their buttons need.

#include <vector>

#include "appkit/constraints.h"

namespace appkit {

// Whether 'view' is a view of <objects>, the content view of a window or the
// view of a view controller.
bool isRootView(const document::Node &view);

// The subview of 'view' with a button that the constraints make equal to it at
// the leading and at the trailing edge, or null.
const document::Node *findSpanningButton(const document::Node &view,
                                         const std::vector<Entry> &entries);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_SPANNING_BUTTONS_H
