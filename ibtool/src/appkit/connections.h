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

#include <string>
#include <utility>
#include <vector>

#include "nib/builder.h"

namespace appkit {

// The connector of an outlet.
resources::Object *makeOutletConnector(resources::Graph &graph,
                                       resources::Object *source,
                                       resources::Object *destination,
                                       const std::string &label);

// The order of connectors by the ids of their objects: ids that are numbers
// come first, by their value; the others by bytes.
typedef std::pair<bool, std::pair<int64_t, std::string>> IDOrder;
IDOrder getIDOrder(const std::string &id);

// Reads the <connections> of all objects of the NIB. The connectors are in the
// order of the archive: outlets, then actions, each by the id of the source
// and outlets then by name. 'firstResponder' is the node that stands for it,
// or null. The double actions and the bindings come after all others and are
// numbered after the accessibility connectors; 'bindings' gets their number.
std::vector<resources::Object *>
makeConnectors(nib::Builder &builder, const document::Node *firstResponder,
               size_t &bindings);

// The connectors that have to be decoded before the connections, registered
// by the compile functions: by decreasing priority, and within one priority in
// the order of the document. Apple's ibtool has them in another order from run
// to run.
std::vector<resources::Object *> makeEarlyConnectors(nib::Builder &builder);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_CONNECTIONS_H
