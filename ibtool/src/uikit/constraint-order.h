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
  bool far;
  Key key;
  // The length that Apple's editor draws for the constraint, which orders
  // two constraints with one key, and the frame of the other item in the
  // coordinates of the view that owns the constraint. 'measured' is false
  // where the length is not known.
  double length;
  nib::Rect otherFrame;
  bool measured;
};

// The view of the controller of 'item' if that is a
// <viewControllerLayoutGuide>, else null.
const document::Node *getGuideView(const document::Node &item);

// The lowest view that both items are in, or are.
const document::Node *findCommonView(const document::Node &first,
                                     const document::Node &second);

// The place of 'item' as seen from 'view' around it. False without the frames.
bool getPlace(const document::Node &item, const document::Node &view,
              const nib::Builder &builder, double &x, double &y);

// Sets the length of the line of a constraint between two items of which
// neither is the view 'holder' that owns it, where it is known.
void measureLine(Entry &entry, const document::Node &holder,
                 const nib::Builder &builder);

// Sets the group of 'entry', the other item, its key and its length. The items
// and the constraint have to be read. False for a constraint without a second
// item that is not of the view 'holder' alone; nothing is set then.
bool setPlace(Entry &entry, const document::Node &holder, int relationRank,
              const nib::Builder &builder);

// Sorts the constraints of one view as the archive has them, and refuses an
// order that is not known.
void sortEntries(std::vector<Entry> &entries, const nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONSTRAINT_ORDER_H
