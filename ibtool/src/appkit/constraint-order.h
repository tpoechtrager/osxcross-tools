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

#ifndef OSXCROSS_IBTOOL_APPKIT_CONSTRAINT_ORDER_H
#define OSXCROSS_IBTOOL_APPKIT_CONSTRAINT_ORDER_H

// The order of the constraints of a view in the archive.

#include <cmath>
#include <string>
#include <vector>

#include "appkit/constraints.h"

namespace appkit {

// The elements whose subviews the constraints of the views around them can be
// about.
bool holdsViews(const std::string &name);

// The views from 'view' down to 'item', without 'view'; false if 'item' is not
// inside of 'view' through the subviews of the elements of holdsViews(): views,
// custom views, stack views and visual effect views. The content view of a box
// stands for the box.
bool getPath(const document::Node &view, const document::Node &item,
             std::vector<const document::Node *> &path);

// How many views are above 'item' up to 'view'.
int getDepth(const document::Node &view, const document::Node &item);

// Whether 'attribute' is a place or a size from left to right.
bool isHorizontal(shared::Attribute attribute);

// A coordinate or size, or a sum of them, that an order depends on is at most
// this far from 0. Multiples of 1/512 up to twice that have exact sums, and
// exact sums of two squares, in a double.
inline bool isBounded(double value) { return std::fabs(value) <= 65536; }

// Opposite edges, as for a space between items.
bool isSpace(shared::Attribute a, shared::Attribute b);

// Whether 'attribute' is an edge, not a center, baseline or size.
bool isEdge(shared::Attribute attribute);

// Sets the line of a constraint of 'view' between two of its items, where it
// is known.
void measureLine(Entry &entry, const document::Node &view,
                 const nib::Frames &frames);

// The square of the distance of the start of the line from the origin.
double getDistance(const Entry &entry);

// Whether nothing but the ids differs.
bool isRepeat(const Entry &a, const Entry &b);

// Whether the order of sorted constraints is known where their lines decide
// it; 'where' gets a constraint of which it is not.
bool hasKnownTies(const std::vector<Entry> &entries,
                  const document::Node *&where);

// Sorts the constraints of 'view' as the archive has them; false, with a
// problem, if the order is not known.
bool sortEntries(std::vector<Entry> &entries, const document::Node &view,
                 const nib::Frames &frames, document::Problems &problems);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_CONSTRAINT_ORDER_H
