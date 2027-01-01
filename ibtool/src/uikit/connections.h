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

#ifndef OSXCROSS_IBTOOL_UIKIT_CONNECTIONS_H
#define OSXCROSS_IBTOOL_UIKIT_CONNECTIONS_H

// The <connections> of a XIB: outlets, outlet collections and actions.

#include <map>
#include <vector>

#include "nib/builder.h"
#include "uikit/connection-list.h"

namespace uikit {

// The <connections> of the objects that 'builder' has compiled, those of a
// XIB.
std::vector<Connection> readXibConnections(nib::Builder &builder);

// What the connections of a NIB of a storyboard can reach beside the objects
// of that NIB. A XIB has none of it.
struct Surroundings {
  struct Proxy {
    resources::Object *object;
    // Where the object counts in the order of connections that are equal
    // otherwise: before the views, by this number.
    int number;
  };
  // By the node that the proxy stands for.
  std::map<const document::Node *, Proxy> proxies;
  // For the outlet "view" that the NIB of the view of a controller has from its
  // owner to 'view', both or neither.
  resources::Object *owner = nullptr;
  const document::Node *view = nullptr;
};

// The UINibConnectionsKey of these connections, whose ends 'builder' has
// compiled or 'surroundings' stands in for.
resources::Object *
makeConnections(const std::vector<Connection> &connections,
                const Surroundings &surroundings, nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONNECTIONS_H
