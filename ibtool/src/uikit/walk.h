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

#ifndef OSXCROSS_IBTOOL_UIKIT_WALK_H
#define OSXCROSS_IBTOOL_UIKIT_WALK_H

// The objects that UINibObjectsKey lists: all that a walk, breadth first,
// reaches from the top-level ones.

#include <vector>

#include "nib/builder.h"

namespace uikit {

// What the walk and the constraints need of an element. Every note of a NIB of
// iOS is one.
struct Note : nib::Note {
  // What the walk goes on with, in this order. Of a constraint its items.
  std::vector<resources::Object *> references;
  // Of a content view its subviews, which its cell lists first.
  std::vector<resources::Object *> children;
  // Not in the list, although constraints refer to it: the content view of a
  // collection view cell that has no id.
  bool unlisted = false;
  // Of a content view, whether it has constraints.
  bool constrained = false;
  // What the walk takes in the place of the object. A safe area that the
  // constraints use is not listed; the list has a guide without a view, where
  // the walk first gets to either.
  resources::Object *listedAs = nullptr;
  // The layout margins of a view, if constraints to them are known to work.
  bool hasMargins = false;
  double top = 0, left = 0, bottom = 0, right = 0;
};

// The note of 'node', which is made on first use.
Note &getNote(const document::Node &node, nib::Builder &builder);

// Whether 'node' is a view that is not in that list and in no other one either,
// such as the content view of a collection view cell that has no id.
bool isUnlisted(const document::Node &node, const nib::Builder &builder);

// The list for 'topLevel'.
std::vector<resources::Object *>
listObjects(const std::vector<resources::Object *> &topLevel,
            const nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_WALK_H
