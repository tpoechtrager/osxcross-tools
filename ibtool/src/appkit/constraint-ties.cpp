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

// Whether the order of sorted constraints with one key is known. It is for all
// of them only if every two of them have to be: the checks go by classes that
// hold for all pairs, so that no two constraints have to be compared but
// neighbours in the sorted order.

#include "appkit/constraint-order.h"

#include <algorithm>
#include <cmath>

namespace appkit {

namespace {

bool isNear(double a, double b) {
  return std::fabs(a - b) <= 1e-6 * std::max(std::fabs(a), std::fabs(b));
}

typedef std::vector<Entry>::const_iterator Iterator;

template <typename Check>
bool isAll(Iterator begin, Iterator end, const Check &check) {
  return std::all_of(begin, end,
                     [&](const Entry &entry) { return check(*begin, entry); });
}

// The same line, which is the same for Apple's tool however it is computed.
bool isSameLine(const Entry &a, const Entry &b) {
  if (isRepeat(a, b))
    return true;
  const nib::Rect &f = a.line.other, &g = b.line.other;
  return a.line.measured && b.line.measured &&
         a.line.anchored == b.line.anchored &&
         a.constraint.multiplier == b.constraint.multiplier && f.x == g.x &&
         f.y == g.y && f.width == g.width && f.height == g.height;
}

// Of lines as long, the one that starts further from the origin of the view
// comes first. [begin, end) start at nearly one distance: the ids decide
// where that is exactly one distance.
bool isOneDistance(Iterator begin, Iterator end) {
  return isAll(begin, end, isSameLine) ||
         isAll(begin, end,
               [](const Entry &a, const Entry &b) {
                 return a.line.startOfFirst && b.line.startOfFirst &&
                        a.line.anchored == b.line.anchored &&
                        a.line.x == b.line.x && a.line.y == b.line.y;
               }) ||
         isAll(begin, end, [](const Entry &a, const Entry &b) {
           return a.line.exactStart && b.line.exactStart &&
                  getDistance(a) == getDistance(b);
         });
}

// Whether lines along anchors that meet are among [begin, end) with and
// without a constant. Both span their items, and Apple's ibtool orders such two
// neither by the ids nor in another way that is known.
bool hasMixedSpans(Iterator begin, Iterator end) {
  bool with = false, without = false;
  for (Iterator i = begin; i != end; ++i)
    if (!i->line.anchored)
      (i->constraint.constant != 0 ? with : without) = true;
  return with && without;
}

// [begin, end) are measured and have nearly one length.
bool isOneLengthKnown(Iterator begin, Iterator end) {
  if (hasMixedSpans(begin, end))
    return false;
  if (isAll(begin, end, isSameLine))
    return true;
  // How Apple rounds two lengths is not measured.
  if (!isAll(begin, end, [](const Entry &a, const Entry &b) {
        return a.line.length == b.line.length && !b.line.rough &&
               b.line.placed &&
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

// [begin, end) have one group and one key.
bool isRunKnown(Iterator begin, Iterator end) {
  if (end - begin < 2 || isAll(begin, end, isRepeat))
    return true;
  if (std::any_of(begin, end, [](const Entry &entry) {
        return !entry.line.measured || !std::isfinite(entry.line.length) ||
               !std::isfinite(getDistance(entry));
      }))
    return false;
  for (Iterator i = begin, next; i != end; i = next) {
    for (next = i + 1; next != end; ++next)
      if (!isNear((next - 1)->line.length, next->line.length))
        break;
    if (!isOneLengthKnown(i, next))
      return false;
  }
  return true;
}

} // unnamed namespace

bool isRepeat(const Entry &a, const Entry &b) {
  return a.first == b.first && a.second == b.second &&
         a.constraint.firstAttribute == b.constraint.firstAttribute &&
         a.constraint.multiplier == b.constraint.multiplier &&
         a.constraint.constant == b.constraint.constant &&
         a.symbolic == b.symbolic && a.order == b.order;
}

double getDistance(const Entry &entry) {
  return entry.line.x * entry.line.x + entry.line.y * entry.line.y;
}

bool hasKnownTies(const std::vector<Entry> &entries,
                  const document::Node *&where) {
  for (Iterator i = entries.begin(), next; i != entries.end(); i = next) {
    next = std::find_if(i + 1, entries.end(), [&](const Entry &entry) {
      return entry.group != i->group || entry.order != i->order;
    });
    if (!isRunKnown(i, next)) {
      where = (i + 1)->node;
      return false;
    }
  }
  return true;
}

} // namespace appkit
