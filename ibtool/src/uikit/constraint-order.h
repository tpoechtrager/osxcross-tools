/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_UIKIT_CONSTRAINT_ORDER_H
#define OSXCROSS_IBTOOL_UIKIT_CONSTRAINT_ORDER_H

#include <tuple>
#include <vector>

#include "nib/builder.h"
#include "shared/constraints.h"

namespace uikit {

typedef std::tuple<int, int, int, int, int, int> Key;

// A constraint of the document, with what decides its place.
struct Entry {
  const document::Node *node;
  const document::Node *first, *second;
  // The item of the group and the other one; null for a constraint of the
  // view alone.
  const document::Node *group, *other;
  shared::Constraint constraint;
  bool symbolic;
  // Whether the other item is the view that owns the constraint.
  bool owned;
  Key key;
  // The line that Apple's editor draws for the constraint orders two
  // constraints with one key: its length, and where it starts in the view
  // that owns the constraint. 'otherFrame' is the other item there.
  // 'measured' and 'placed' are false where the length or the start is not
  // known, 'rough' where the length is a sum of fractions that Apple's tool
  // can round apart from another one that it meets here.
  double length;
  double lineX, lineY;
  nib::Rect otherFrame;
  bool measured;
  bool placed;
  bool rough;
  // The line goes from anchor to anchor; else it spans both items.
  bool anchored;
  // Whether the start is free of rounding, and whether its place across is
  // computed from the first item alone.
  bool exactStart;
  bool startOfFirst;
};

// The view of the controller of 'item' if that is a
// <viewControllerLayoutGuide>, else null.
const document::Node *getGuideView(const document::Node &item);

// The lowest view that both items are in, or are.
const document::Node *findCommonView(const document::Node &first,
                                     const document::Node &second);

// Whether sums of a place along both directions have no rounding.
struct Exactness {
  bool x, y;
};

// The place of 'item' as seen from 'view' around it. False without the frames.
// 'exact' gets whether every value that was added up is exact.
bool getPlace(const document::Node &item, const document::Node &view,
              const nib::Builder &builder, double &x, double &y,
              Exactness *exact = nullptr);

// Whether 'value' is a fraction that sums keep as it is.
bool isExactValue(double value);

// Whether 'attribute' is an edge, not a center, margin, baseline or dimension.
bool isEdge(shared::Attribute attribute);

// Whether 'attribute' is a place or a size from left to right.
bool isHorizontal(shared::Attribute attribute);

// Sets the length and the start of the line of a constraint between two items
// of which neither is the view 'holder' that owns it, where they are known.
void measureLine(Entry &entry, const document::Node &holder,
                 const nib::Builder &builder);

// Sets the group of 'entry', the other item, its key and its length. The items
// and the constraint have to be read. False for a constraint without a second
// item that is not of the view 'holder' alone; nothing is set then.
bool setPlace(Entry &entry, const document::Node &holder, int relationRank,
              const nib::Builder &builder);

// The square of the distance of the start of the line from the origin.
double getDistance(const Entry &entry);

// Refuses sorted constraints with one key of which the order is not known.
void checkTies(const std::vector<Entry> &entries,
               document::Problems &problems);

// Sorts the constraints of one view as the archive has them, and refuses an
// order that is not known.
void sortEntries(std::vector<Entry> &entries, const nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONSTRAINT_ORDER_H
