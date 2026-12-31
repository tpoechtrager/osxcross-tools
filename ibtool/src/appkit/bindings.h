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

#ifndef OSXCROSS_IBTOOL_APPKIT_BINDINGS_H
#define OSXCROSS_IBTOOL_APPKIT_BINDINGS_H

// The bindings of a NIB.

#include <vector>

#include "nib/builder.h"

namespace appkit {

// The connectors of the <binding>s of one object, 'nodes', in the order of the
// archive. None, with a problem, if their previous bindings do not form
// chains.
std::vector<resources::Object *>
makeBindings(const std::vector<const document::Node *> &nodes,
             const document::Node &source, nib::Builder &builder);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_BINDINGS_H
