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

#include "uikit/connection-numbers.h"

#include <cstddef>
#include <set>

#include "uikit/static-cells.h"

namespace uikit {

std::vector<const document::Node *>
orderOutside(const Connections &connections, const document::Node &view,
             document::Problems &problems) {
  std::vector<const document::Node *> order;
  std::set<const document::Node *> numbered;
  // Segue templates get the numbers after all other objects.
  const auto number = [&](const document::Node *node) {
    if (node && node->getName() != "segue" && numbered.insert(node).second)
      order.push_back(node);
  };

  // Apple's ibtool does not number several collections in the order of their
  // labels or of the document.
  std::set<const document::Node *> collected;
  size_t collections = 0;
  for (const Collection &collection : connections.collections) {
    collections += !collection.outside.empty();
    collected.insert(collection.outside.begin(), collection.outside.end());
  }
  if (collections > 1 && collected.size() > 1)
    problems.add(view, "Several outlet collections that name different "
                       "objects outside of the view are not supported.");
  for (const Collection &collection : connections.collections)
    for (const document::Node *node : collection.outside)
      number(node);

  // Of connections that only their places tell apart, Apple's ibtool does not
  // always number in the order of the list. It does in a view with static
  // cells where all of them name tap recognizers, which was measured, but not
  // where the controller is among them.
  for (const std::vector<ConnectionEntry> *kind :
       {&connections.outlets, &connections.actions})
    for (size_t first = 0, end = 0; first < kind->size(); first = end) {
      std::set<const document::Node *> added;
      bool recognizers = hasStaticCells(view);
      for (end = first;
           end < kind->size() && (*kind)[end].equalsUpToPlaces((*kind)[first]);
           ++end) {
        const document::Node *node = (*kind)[end].outside;
        if (!node || node->getName() == "segue")
          continue;
        recognizers &= node->getName() == "tapGestureRecognizer";
        if (!numbered.count(node))
          added.insert(node);
      }
      if (added.size() > 1 && !recognizers)
        problems.add(view, "Connections \"" + (*kind)[first].label +
                               "\" that differ only in the object outside of "
                               "the view are not supported.");
      for (size_t i = first; i < end; ++i)
        number((*kind)[i].outside);
    }
  return order;
}

} // namespace uikit
