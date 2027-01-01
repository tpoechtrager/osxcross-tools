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

// Whether the order of the constraints with one key is known. Every two of
// them have to be: the checks go by classes that hold for all pairs, so that
// no two constraints have to be compared but neighbours in the sorted order.

#include "uikit/constraint-order.h"

#include <algorithm>
#include <cmath>

namespace uikit {

namespace {

// Two constraints of the same items and values go by the ids.
bool isRepeat(const Entry &a, const Entry &b) {
  return a.first == b.first && a.second == b.second &&
         a.symbolic == b.symbolic &&
         a.constraint.constant == b.constraint.constant &&
         a.constraint.multiplier == b.constraint.multiplier;
}

// The same line, which is the same for Apple's tool however it is computed.
bool isSameLine(const Entry &a, const Entry &b) {
  if (isRepeat(a, b))
    return true;
  const nib::Rect &f = a.otherFrame, &g = b.otherFrame;
  return a.measured && b.measured && a.anchored == b.anchored &&
         a.constraint.multiplier == b.constraint.multiplier && f.x == g.x &&
         f.y == g.y && f.width == g.width && f.height == g.height;
}

// Constraints of the view that owns them between an edge or a dimension of it
// and one of the same item go by the ids, whatever their constants.
bool isOwnedPair(const Entry &a, const Entry &b) {
  const auto isPlain = [](shared::Attribute attribute) {
    return isEdge(attribute) || attribute == shared::WIDTH ||
           attribute == shared::HEIGHT;
  };
  const shared::Attribute first = a.constraint.firstAttribute;
  const shared::Attribute second = a.constraint.secondAttribute;
  // Of the two directions only dimensions were measured together.
  const bool oneWay = isHorizontal(first) == isHorizontal(second) ||
                      (!isEdge(first) && !isEdge(second));
  return a.owned && a.first == b.first && a.second == b.second &&
         !a.symbolic && !b.symbolic && isPlain(first) && isPlain(second) &&
         oneWay && a.constraint.multiplier == b.constraint.multiplier;
}

bool isNear(double a, double b) {
  return std::fabs(a - b) <= 1e-6 * std::max(std::fabs(a), std::fabs(b));
}

typedef std::vector<Entry>::const_iterator Iterator;

template <typename Check>
bool isAll(Iterator begin, Iterator end, const Check &check) {
  return std::all_of(begin, end,
                     [&](const Entry &entry) { return check(*begin, entry); });
}

// Of lines as long, the one that starts further from the origin of the view
// comes first. [begin, end) start at nearly one distance: the ids decide
// where that is exactly one distance.
bool isOneDistance(Iterator begin, Iterator end) {
  return isAll(begin, end, isSameLine) ||
         isAll(begin, end,
               [](const Entry &a, const Entry &b) {
                 return a.startOfFirst && b.startOfFirst &&
                        a.anchored == b.anchored &&
                        a.lineX == b.lineX && a.lineY == b.lineY;
               }) ||
         isAll(begin, end, [](const Entry &a, const Entry &b) {
           return a.exactStart && b.exactStart &&
                  getDistance(a) == getDistance(b);
         });
}

// [begin, end) are measured and have nearly one length.
bool isOneLengthKnown(Iterator begin, Iterator end) {
  if (isAll(begin, end, isSameLine))
    return true;
  // How Apple rounds two lengths is not measured.
  if (!isAll(begin, end, [](const Entry &a, const Entry &b) {
        return a.length == b.length && !b.rough && b.placed &&
               a.constraint.multiplier == b.constraint.multiplier;
      }))
    return false;
  for (Iterator i = begin, next; i != end; i = next) {
    for (next = i + 1; next != end; ++next)
      if (!isNear(getDistance(*(next - 1)), getDistance(*next)))
        break;
    if (!isOneDistance(i, next))
      return false;
  }
  return true;
}

// [begin, end) have one key.
bool isRunKnown(Iterator begin, Iterator end) {
  if (end - begin < 2)
    return true;
  if (std::any_of(begin, end, [](const Entry &entry) {
        return !std::isfinite(entry.length) ||
               !std::isfinite(getDistance(entry));
      }))
    return false;
  if (std::any_of(begin, end,
                  [](const Entry &entry) { return !entry.measured; }))
    return isAll(begin, end, isRepeat) || isAll(begin, end, isOwnedPair);
  for (Iterator i = begin, next; i != end; i = next) {
    for (next = i + 1; next != end; ++next)
      if (!isNear((next - 1)->length, next->length))
        break;
    if (!isOneLengthKnown(i, next))
      return false;
  }
  return true;
}

} // unnamed namespace

double getDistance(const Entry &entry) {
  return entry.lineX * entry.lineX + entry.lineY * entry.lineY;
}

void checkTies(const std::vector<Entry> &entries,
               document::Problems &problems) {
  for (Iterator i = entries.begin(), next; i != entries.end(); i = next) {
    next = std::find_if(i + 1, entries.end(), [&](const Entry &entry) {
      return entry.group != i->group || entry.key != i->key;
    });
    if (!isRunKnown(i, next))
      problems.add(*(i + 1)->node,
                   "The order of two constraints of one kind is not known.");
  }
}

} // namespace uikit
