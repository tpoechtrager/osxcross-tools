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

#ifndef OSXCROSS_IBTOOL_UIKIT_CONNECTION_NUMBERS_H
#define OSXCROSS_IBTOOL_UIKIT_CONNECTION_NUMBERS_H

// The numbers of the proxies of the objects outside of a NIB.

#include <vector>

#include "document/document.h"
#include "document/problems.h"
#include "uikit/connection-entries.h"

namespace uikit {

// The objects outside of the NIB of 'view', which is of 'controller' or in
// it, in the order in which the list first names
// them, which numbers their proxies. Where the order of the list itself
// depends on more than what was measured, two new objects are one too many.
std::vector<const document::Node *>
orderOutside(const Connections &connections, const document::Node &view,
             const document::Node *controller, document::Problems &problems);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONNECTION_NUMBERS_H
