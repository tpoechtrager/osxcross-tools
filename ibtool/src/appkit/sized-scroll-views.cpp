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

#include "appkit/sized-scroll-views.h"

namespace appkit {

namespace {

// Whether the views beside it give the view its size on one axis.
bool isSizedByOthers(const Ties &tie) {
  for (int axis = 0; axis < 2; ++axis) {
    const bool *position = tie.position[axis];
    if (tie.size[axis] ||
        (position[0] + position[1] + position[2] >= 2 && !tie.fixed[axis]))
      return true;
  }
  return false;
}

bool hasTable(const document::Node &scrollView) {
  const document::Node *clip =
      document::findChild(scrollView, "clipView", "contentView");
  const document::Node *subviews =
      clip ? document::findChild(*clip, "subviews", "") : nullptr;
  if (!subviews)
    return false;
  for (const document::Node *child : subviews->getChildren())
    if (child->getName() == "tableView" || child->getName() == "outlineView")
      return true;
  return false;
}

} // unnamed namespace

// Placeholders count as ties: Apple's ibtool lays out with them.
void addTies(const document::Node *const (&items)[2],
             const document::Node *const (&guides)[2],
             const shared::Constraint &constraint, bool placeholder,
             AllTies &ties) {
  const int attributes[2] = {constraint.firstAttribute,
                             constraint.secondAttribute};
  for (int i = 0; i < 2; ++i) {
    const document::Node *item = items[i];
    if (!item || !item->getParent() || !item->getParent()->getParent())
      continue;
    const document::Node *other = items[1 - i];
    // A guide is taken as a view beside it.
    const bool beside =
        other && other != item &&
        (other != item->getParent()->getParent() || guides[1 - i]);
    int axis = 0, side = -1;
    switch (attributes[i]) {
    case shared::LEADING: side = 0; break;
    case shared::TRAILING: side = 1; break;
    case shared::CENTER_X: side = 2; break;
    case shared::TOP: axis = 1, side = 0; break;
    case shared::BOTTOM: axis = 1, side = 1; break;
    case shared::CENTER_Y:
    case shared::BASELINE:
    case shared::FIRST_BASELINE: axis = 1, side = 2; break;
    case shared::HEIGHT: axis = 1; break;
    case shared::WIDTH: break;
    default: continue;
    }
    Ties &tie = ties[item->getIndex()];
    tie.view = item;
    if (side >= 0) {
      tie.position[axis][side] = tie.position[axis][side] || beside;
    } else if (beside) {
      tie.size[axis] = true;
    } else if (!other && !placeholder && constraint.relation == 0 &&
               constraint.priority == 1000) {
      tie.fixed[axis] = true;
    }
  }
}

void refuseSizedScrollViews(const AllTies &ties, nib::Builder &builder) {
  if (builder.getPass().target.deployment >= target::Version(15, 0))
    return;
  for (const auto &entry : ties) {
    const document::Node &view = *entry.second.view;
    if (view.getName() == "scrollView" && isSizedByOthers(entry.second) &&
        !document::findValue(view, "misplaced") && hasTable(view))
      document::Reader(view, builder.getPass().problems)
          .refuseElement("with a table and a size that the views beside it "
                         "give is not supported below macOS 15.0");
  }
}

} // namespace appkit
