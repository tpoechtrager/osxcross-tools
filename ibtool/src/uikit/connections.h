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
#include <utility>
#include <vector>

#include "nib/builder.h"
#include "uikit/connection-list.h"
#include "uikit/storyboard.h"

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
    size_t number; // of the proxy for an outside object, from 1
  };
  // By the node that the proxy stands for.
  std::map<const document::Node *, Proxy> proxies;
  resources::Object *owner = nullptr;
  // The data source of static cells, or null. 'owner' has the first outlet of
  // the list to it.
  resources::Object *dataSource = nullptr;
  // The NIB of the view of a controller has the outlet "view" from 'owner' to
  // this.
  const document::Node *view = nullptr;
  // The NIB of a prototype has its order of connections from this, its cell or
  // reusable view.
  const document::Node *prototype = nullptr;
  // The NIB of a controller has this and the proxy for the storyboard, and the
  // outlets "storyboard" and "sceneViewController".
  const document::Node *controller = nullptr;
  resources::Object *storyboard = nullptr;
  // The children in the NIB of a controller, depth first, which have a
  // storyboard proxy of their own unless they are references.
  struct Child {
    const document::Node *node;
    resources::Object *storyboard; // null for a reference
  };
  std::vector<Child> children;
  // The place by which the connections of a bar button item are ordered.
  std::map<const document::Node *, int64_t> itemPlaces;
  // The <segue>s of all controllers of the NIB with their templates, in the
  // order of the controllers and of their templates.
  struct Template {
    const document::Node *segue;
    resources::Object *object;
    const document::Node *controller;
    size_t place; // of the controller in 'children' from 1, 0 for 'controller'
  };
  std::vector<Template> templates;
  std::map<const document::Node *, resources::Object *> templatesBySegue;
};

// The objects of other NIBs that the NIB of the view of a controller has
// proxies for, in the order of their numbers. It is known before any NIB is
// made. Connections for which it was not measured are a problem.
std::vector<const document::Node *> numberOutside(const Archive &archive,
                                                  const nib::Pass &pass);

// The UINibConnectionsKey of these connections, whose ends 'builder' has
// compiled or 'surroundings' stands in for.
resources::Object *
makeConnections(const std::vector<Connection> &connections,
                const Surroundings &surroundings, nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONNECTIONS_H
