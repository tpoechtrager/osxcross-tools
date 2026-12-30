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

#ifndef OSXCROSS_IBTOOL_UIKIT_CONSTRAINTS_H
#define OSXCROSS_IBTOOL_UIKIT_CONSTRAINTS_H

#include <vector>

#include "nib/builder.h"

namespace uikit {

enum Attribute {
  NONE = 0,
  LEFT = 1,
  RIGHT = 2,
  TOP = 3,
  BOTTOM = 4,
  LEADING = 5,
  TRAILING = 6,
  WIDTH = 7,
  HEIGHT = 8,
  CENTER_X = 9,
  CENTER_Y = 10
};

// An NSLayoutConstraint with the usual values left out. 'second' may be null.
struct Constraint {
  resources::Object *first;
  Attribute firstAttribute;
  resources::Object *second;
  Attribute secondAttribute;
  int relation; // -1 at most, 0 equal, 1 at least
  double multiplier;
  double constant;
  int priority;
};

void setConstraint(resources::Object &object, const Constraint &constraint,
                   bool archived);

// The <constraints> of 'holder' as objects, in the order of the archive.
// 'child' is its only subview, or null; 'guide' its safe area, or null. The
// names of the constraints are only checked, and 'named' gets the nodes of
// the items.
std::vector<resources::Object *>
makeConstraints(const document::Node &holder, const document::Node *child,
                const document::Node *guide, nib::Builder &builder,
                std::vector<const document::Node *> &named);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONSTRAINTS_H
