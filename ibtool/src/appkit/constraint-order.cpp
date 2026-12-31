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

// The order of the constraints of a view in Apple's archive follows from the
// document. It was fitted to the reference outputs and checked with XIBs of
// random views and constraints on macOS 27.3 (Xcode 27.3). What that does not
// cover is refused.
//
//   - The constraints of the view with itself come first.
//   - Then one group for each subview that a constraint is about: its first
//     item, or the second one if the first is the view.
//   - The groups are ordered by the distance of the top left corner of the
//     subview from that of the view, then by x, then by the id. A subview comes
//     before what is inside of it.
//   - In a group: items deeper in another subview, then the view, then
//     siblings; in each of these by attribute, second attribute, priority and
//     relation.
//   - Constraints that are equal in everything are ordered by their ids.
//
// One more case of constraints that differ only in the second item is known:
// from one view to two others that are in line with each other, all three of
// one size (compareInLine()). Apple's ibtool puts the constraint to the farther
// one first. That was measured with custom views in the content view and in a
// custom view, with integer and fraction coordinates, overlapping or not, and
// with equal priorities and relations of any kind.
//
// Refused are, among others, two views whose distances differ by less than a
// point, a view less than a point from the common one, and views in a stack
// view: Apple's ibtool gives other results for some of these. Constants,
// multipliers, symbolic constants, other views and other owners were not
// measured.

#include "appkit/constraint-order.h"
#include "appkit/views.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace appkit {

namespace {

// Whether nothing but the ids differs.
bool isSame(const Entry &a, const Entry &b) {
  return a.first == b.first && a.second == b.second &&
         a.constraint.firstAttribute == b.constraint.firstAttribute &&
         a.constraint.multiplier == b.constraint.multiplier &&
         a.constraint.constant == b.constraint.constant &&
         a.symbolic == b.symbolic && a.order == b.order;
}

// Ids that are numbers come first, by their value; the others by bytes.
bool isBefore(const std::string &a, const std::string &b) {
  int64_t first = 0, second = 0;
  const bool number = document::parseInteger(a, first);
  if (number != document::parseInteger(b, second))
    return number;
  return number ? first < second : a < b;
}

struct Corner {
  double x, top, square; // of the top left, from that of the parent
};

Corner getCorner(const document::Node &view, const document::Node &parent,
                 const nib::Frames &frames) {
  const nib::Rect &rect = *frames.find(view);
  const double top = frames.find(parent)->height - rect.y - rect.height;
  return {rect.x, top, rect.x * rect.x + top * top};
}

bool isInside(const document::Node &view, const document::Node &parent,
              const nib::Frames &frames) {
  const nib::Rect &rect = *frames.find(view);
  const nib::Rect &outer = *frames.find(parent);
  return rect.x >= 0 && rect.y >= 0 && rect.x + rect.width <= outer.width &&
         rect.y + rect.height <= outer.height;
}

// -1 or 1 for two constraints from one view to the same attribute of two
// others, 0 if the case of the file comment does not apply. The two others are
// in a row for the width and the vertical positions, and in a column for the
// height and the horizontal ones.
int compareInLine(const Entry &a, const Entry &b, const document::Node &view,
                  const nib::Frames &frames) {
  using namespace shared;
  const Attribute attribute = a.constraint.firstAttribute;
  const bool row = attribute == WIDTH || attribute == TOP ||
                   attribute == BOTTOM || attribute == CENTER_Y;
  const bool column = attribute == HEIGHT || attribute == LEADING ||
                      attribute == TRAILING || attribute == CENTER_X;
  if (!(row || column) || a.first != b.first || !a.second || !b.second)
    return 0;
  if (view.getName() != "view" && view.getName() != "customView")
    return 0;
  for (const Entry *entry : {&a, &b})
    if (entry->constraint.firstAttribute != attribute ||
        entry->constraint.secondAttribute != attribute ||
        entry->constraint.multiplier != 1 || entry->constraint.constant != 0 ||
        entry->symbolic)
      return 0;
  for (const document::Node *item : {a.first, a.second, b.second})
    if (item == &view || item->getName() != "customView" ||
        getViewAbove(*item) != &view)
      return 0;
  const nib::Rect &own = *frames.find(*a.first);
  const nib::Rect &one = *frames.find(*a.second);
  const nib::Rect &two = *frames.find(*b.second);
  for (const nib::Rect *rect : {&one, &two})
    if (rect->width != own.width || rect->height != own.height)
      return 0;
  if (row ? one.y != two.y : one.x != two.x)
    return 0;
  const double first = std::fabs(row ? one.x - own.x : one.y - own.y);
  const double second = std::fabs(row ? two.x - own.x : two.y - own.y);
  // Also for distances that differ only by rounding.
  if (first < 1 || second < 1 || std::fabs(first - second) < 1)
    return 0;
  return first > second ? -1 : 1;
}

} // unnamed namespace

bool holdsViews(const std::string &name) {
  return name == "box" || name == "view" || name == "customView" ||
         name == "stackView" || name == "visualEffectView";
}

bool getPath(const document::Node &view, const document::Node &item,
             std::vector<const document::Node *> &path) {
  path.clear();
  if (item.getName() == "viewLayoutGuide" && item.getParent() == &view) {
    path.push_back(&item);
    return true;
  }
  for (const document::Node *at = &item; at != &view;) {
    const document::Node *above = getViewAbove(*at);
    if (!above)
      return false;
    if (above->getName() == "box") {
      // The content view stands for the box, but not as an item.
      if (at == &item)
        return false;
      at = above;
      continue;
    }
    path.push_back(at);
    at = above;
    if (!holdsViews(at->getName()))
      return false;
  }
  std::reverse(path.begin(), path.end());
  return true;
}

int compareConstraints(const Entry &a, const Entry &b,
                       const document::Node &view, const nib::Frames &frames) {
  if (a.group != b.group) {
    if (!a.group || !b.group)
      return a.group ? 1 : -1;
    std::vector<const document::Node *> first, second;
    getPath(view, *a.group, first);
    getPath(view, *b.group, second);
    if (std::find(second.begin(), second.end(), a.group) != second.end())
      return -1;
    if (std::find(first.begin(), first.end(), b.group) != first.end())
      return 1;
    // Deeper subviews of different views are not measured.
    if (first.size() != 1 || second.size() != 1)
      return 0;
    // The view, or the content view of the box.
    const bool g1 = a.group->getName() == "viewLayoutGuide";
    const bool g2 = b.group->getName() == "viewLayoutGuide";
    const document::Node &parent =
        g1 ? (g2 ? view : *getViewAbove(*b.group))
           : *getViewAbove(*a.group);
    // A guide counts as an empty view at the origin.
    const double height = frames.find(view)->height;
    const Corner one =
        g1 ? Corner{0, height, height * height}
           : getCorner(*a.group, parent, frames);
    const Corner two =
        g2 ? Corner{0, height, height * height}
           : getCorner(*b.group, parent, frames);
    if (one.square != two.square) {
      // Nearly equal distances are not measured. Which of the two is 'a' must
      // not matter.
      if (std::fabs(one.square - two.square) <
          1e-6 * std::max(one.square, two.square))
        return 0;
      return one.square < two.square ? -1 : 1;
    }
    // Measured for subviews inside of the view only.
    if ((one.x != two.x || one.top != two.top) &&
        !((g1 || isInside(*a.group, parent, frames)) &&
          (g2 || isInside(*b.group, parent, frames))))
      return 0;
    if (one.x != two.x)
      return one.x < two.x ? -1 : 1;
    return isBefore(a.group->getID(), b.group->getID()) ? -1 : 1;
  }
  if (a.order != b.order)
    return a.order < b.order ? -1 : 1;
  if (!isSame(a, b))
    return compareInLine(a, b, view, frames);
  return isBefore(a.node->getID(), b.node->getID()) ? -1 : 1;
}

} // namespace appkit
