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

#include "appkit/spanning-buttons.h"

#include <map>

#include "appkit/views.h"

namespace appkit {

namespace {

bool isButton(const document::Node &node) {
  return node.getName() == "button" || node.getName() == "popUpButton";
}

// Whether 'node' is a button or has one among the views in it. Apple's ibtool
// leaves those in the items of a tab view that are not shown.
bool holdsButton(const document::Node &node) {
  if (isButton(node))
    return true;
  for (const document::Node *view : getSubviews(node))
    if (holdsButton(*view))
      return true;
  return false;
}

} // unnamed namespace

bool isRootView(const document::Node &view) {
  const document::Node *parent = view.getParent();
  return !getViewAbove(view) &&
         (view.getName() == "view" || view.getName() == "customView") &&
         (parent->getName() == "objects" ||
          parent->getName() == "viewController" ||
          view.getKey() == "contentView");
}

const document::Node *findSpanningButton(const document::Node &view,
                                         const std::vector<Entry> &entries) {
  std::map<const document::Node *, int> edges;
  for (const Entry &entry : entries) {
    const shared::Constraint &constraint = entry.constraint;
    int edge = 0;
    for (const shared::Attribute side : {shared::LEADING, shared::TRAILING})
      if (constraint.firstAttribute == side &&
          constraint.secondAttribute == side)
        edge = side == shared::LEADING ? 1 : 2;
    if (!edge || entry.placeholder || constraint.relation != 0)
      continue;
    // The other item of an entry with a group is the view or its guide.
    const document::Node *other =
        entry.first == entry.group ? entry.second : entry.first;
    if (entry.group && (other == &view || other == entry.guides[0] ||
                        other == entry.guides[1]))
      edges[entry.group] |= edge;
  }
  for (const auto &child : edges)
    if (child.second == 3 && holdsButton(*child.first))
      return child.first;
  return nullptr;
}

} // namespace appkit
