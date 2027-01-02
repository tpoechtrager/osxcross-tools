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

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "nib/builder.h"
#include "uikit/variations.h"

namespace uikit {

// The name by which the builder of a NIB knows the empty array that the lists
// of its top object share.
const char *const EmptyListName = "emptyList";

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
  // Of a table view cell, once it was asked for: the ids of its
  // detailTextLabel and its textLabel, or null.
  bool hasLabelIds = false;
  const std::string *labelIds[2] = {nullptr, nullptr};
  // What the walk takes in the place of the object. A safe area that the
  // constraints use is not listed; the list has a guide without a view, where
  // the walk first gets to either.
  resources::Object *listedAs = nullptr;
  // The layout margins of a view, if constraints to them are known to work.
  bool hasMargins = false;
  double top = 0, left = 0, bottom = 0, right = 0;
  // The variations of the element, and the masks of its subviews and
  // constraints, as readSizeClasses() has read and checked them.
  std::vector<Variation> variations;
  std::vector<std::pair<Traits, Mask>> subviewMasks, constraintMasks;
  // Of a constraint or view: a mask excludes it for the default traits.
  bool uninstalled = false;
  // Of an element with <constraints>: these and their objects, in the order of
  // the archive.
  std::vector<std::pair<const document::Node *, resources::Object *>>
      constraints;
  // Constraints of elements above that Apple's ibtool gives to this view, and
  // of a constraint that it is one of these.
  std::vector<const document::Node *> movedHere;
  bool moved = false;
  // Of the root of the document, once it was asked for: the ids that a mask
  // of size classes includes or excludes.
  bool hasMaskedIds = false;
  std::set<std::string> maskedIds;
};

// The note of 'node', which is made on first use.
Note &getNote(const document::Node &node, nib::Builder &builder);

// Whether 'node' is a view that is not in that list and in no other one either,
// such as the content view of a collection view cell that has no id.
bool isUnlisted(const document::Node &node, const nib::Builder &builder);

// For each object of that list, the object through which the walk got to it
// first; null for 'topLevel'.
std::map<const resources::Object *, const resources::Object *>
findReferrers(const std::vector<resources::Object *> &topLevel,
              const nib::Builder &builder);

// The list for 'topLevel'.
std::vector<resources::Object *>
listObjects(const std::vector<resources::Object *> &topLevel,
            const nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_WALK_H
