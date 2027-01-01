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

// The <connections> of a NIB: outlets, outlet collections and actions.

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
    // It stands for an object of another NIB, which the NIB has to number.
    // The First Responder has a proxy of another kind.
    bool outside;
  };
  // By the node that the proxy stands for.
  std::map<const document::Node *, Proxy> proxies;
  resources::Object *owner = nullptr;
  // The NIB of the view of a controller has the outlet "view" from 'owner' to
  // this.
  const document::Node *view = nullptr;
  // The NIB of a controller has this and the proxy for the storyboard, and the
  // outlets "storyboard" and "sceneViewController".
  const document::Node *controller = nullptr;
  resources::Object *storyboard = nullptr;
};

// The UINibConnectionsKey of these connections, whose ends 'builder' has
// compiled or 'surroundings' stands in for. 'outside', which only the NIB of a
// view needs, gets the objects of the proxies that the connections name, in
// the order of their numbers. Connections for which that order was not
// measured are a problem.
resources::Object *
makeConnections(const std::vector<Connection> &connections,
                const Surroundings &surroundings, nib::Builder &builder,
                std::vector<const document::Node *> *outside = nullptr);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONNECTIONS_H
