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

#ifndef OSXCROSS_IBTOOL_APPKIT_CONNECTIONS_H
#define OSXCROSS_IBTOOL_APPKIT_CONNECTIONS_H

// The outlets and actions of a NIB.

#include <vector>

#include "nib/builder.h"

namespace appkit {

// Reads the <connections> of all objects of the NIB. The connectors are in the
// order of the archive: outlets, then actions, each by the id of the source
// and outlets then by name. 'firstResponder' is the node that stands for it,
// or null.
std::vector<resources::Object *>
makeConnectors(nib::Builder &builder, const document::Node *firstResponder);

// A stack view with views has to be decoded before the connections. Apple's
// ibtool writes a connector for each one that does it; their order is not
// known, so a second one is a problem.
std::vector<resources::Object *> makeEarlyConnectors(nib::Builder &builder);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_CONNECTIONS_H
