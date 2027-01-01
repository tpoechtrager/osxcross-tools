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

#ifndef OSXCROSS_IBTOOL_UIKIT_CONNECTION_ENTRIES_H
#define OSXCROSS_IBTOOL_UIKIT_CONNECTION_ENTRIES_H

// The outlets, actions and collections of a NIB in the making, and their order.

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "common/formats/resources/object-graph.h"
#include "document/document.h"

namespace uikit {

// The places of the proxies, before that of any node: the owner, the First
// Responder, then the others as the document has their objects.
const int64_t ProxyPlaces = 1000000;
const int64_t OwnerPlace = -2 * ProxyPlaces;
// More than a controller has templates.
const int64_t TemplatePlaces = 1000000000;

// The groups of the outlets of the NIB of a controller: that to the
// storyboard, those of its children to theirs, those of the controller, those
// of the children and then all others. The NIB of a view and a XIB have only
// others. Apple's ibtool writes the second group in an order that can change
// from run to run. The one here is what it mostly wrote for small documents:
// containers before the other controllers, each depth first.
enum Group { STORYBOARD, CHILD_STORYBOARD, OF_CONTROLLER, OF_CHILD, OTHER };

struct ConnectionEntry {
  // Outlets by their group and label, actions by their events and then the
  // label. Of equal ones the classes of the source and then of the destination
  // decide, as Interface Builder names them, and then their places in the
  // document. 'events' also orders the second group.
  Group group;
  int64_t events;
  std::string label;
  std::string sourceClass, destinationClass;
  int64_t source, destination; // places in the document, proxies before them
  resources::Object *connector;
  const document::Node *outside; // the end that a proxy stands for, or null
  // The source is not a view that 'viewPlaces' has.
  bool unplaced;

  // All but the places decides between these.
  bool equalsUpToPlaces(const ConnectionEntry &other) const {
    return std::tie(group, events, label, sourceClass, destinationClass) ==
           std::tie(other.group, other.events, other.label, other.sourceClass,
                    other.destinationClass);
  }

  bool operator<(const ConnectionEntry &other) const {
    return std::tie(group, events, label, sourceClass, destinationClass,
                    source, destination) <
           std::tie(other.group, other.events, other.label, other.sourceClass,
                    other.destinationClass, other.source, other.destination);
  }
};

struct Collection {
  const document::Node *source;
  std::string label, className;
  std::vector<resources::Object *> members;
  std::vector<const document::Node *> outside;
};

struct Connections {
  std::vector<Collection> collections;
  // Where in 'collections' the one of a source and a label is.
  std::map<std::pair<const document::Node *, std::string>, size_t> groups;
  std::vector<ConnectionEntry> outlets, actions;
  // The places of the views in the NIB of a view of a storyboard, else empty.
  std::map<const document::Node *, int64_t> viewPlaces;
  // The children in the NIB of a controller by their places in
  // Surroundings::children.
  std::map<const document::Node *, int64_t> childPlaces;
};

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONNECTION_ENTRIES_H
