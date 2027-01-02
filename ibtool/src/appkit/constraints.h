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

#ifndef OSXCROSS_IBTOOL_APPKIT_CONSTRAINTS_H
#define OSXCROSS_IBTOOL_APPKIT_CONSTRAINTS_H

// The constraints of macOS views: which are supported and their order in the
// archive.

#include <map>
#include <tuple>
#include <vector>

#include "nib/builder.h"
#include "shared/constraints.h"

namespace appkit {

// The line that Apple's editor draws for a constraint, which orders two
// constraints with one key: its length, and where it starts in the view that
// owns the constraint, with the origin at the top left. 'other' is the frame
// of the second item there. 'measured' and 'placed' are false where the length
// or the start is not known, 'rough' where the length is a sum of fractions
// that Apple's tool can round apart from another one that it meets here.
struct Line {
  double length, x, y;
  nib::Rect other;
  bool measured, placed, rough;
  // The line goes from anchor to anchor; else it spans both items.
  bool anchored;
  // Whether the start is free of rounding, and whether its place across is
  // computed from the first item alone.
  bool exactStart, startOfFirst;
};

// A constraint of the document.
struct Entry {
  const document::Node *node;
  const document::Node *first, *second;
  // The safe area guide in place of the first or second item, or null.
  const document::Node *guides[2];
  // The subview that the constraint belongs to, null for the view itself.
  const document::Node *group;
  shared::Constraint constraint;
  bool placeholder, symbolic;
  // In the group.
  std::tuple<int, int, int, int, int> order;
  Line line; // of a constraint between two items other than the view
};

// What the <constraints> lists of the views say, by the position of the view
// in the document: the constraints that are no placeholders, in the order of
// the archive.
struct ViewList {
  const document::Node *view;
  std::vector<Entry> entries;
};

struct Constraints {
  std::map<size_t, ViewList> views;
};

// The nodes of the constraints of a view in the archive, by the position of
// the view in the document.
typedef std::map<size_t, std::vector<const document::Node *>> ViewConstraints;

// Reads and checks the constraints at 'roots' and below, and tells the builder
// which views they are about. Before the views are compiled; nothing else
// reads a constraint.
void readConstraints(const std::vector<const document::Node *> &roots,
                     nib::Builder &builder, Constraints &constraints);

// Whether the constraints of the document give the view a position and a size
// on both axes.
bool hasGivenFrame(const document::Node &view, const nib::Builder &builder);

// Makes the objects, after those of the views.
void makeConstraints(const Constraints &constraints, nib::Builder &builder,
                     ViewConstraints &archived);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_CONSTRAINTS_H
