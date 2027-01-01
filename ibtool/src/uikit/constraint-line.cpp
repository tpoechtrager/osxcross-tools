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

#include "uikit/constraint-order.h"

#include <algorithm>
#include <cmath>

namespace uikit {

bool isExactValue(double value) {
  return value * 256 == std::floor(value * 256);
}

bool isHorizontal(shared::Attribute attribute) {
  switch (attribute) {
  case shared::LEFT:
  case shared::RIGHT:
  case shared::LEADING:
  case shared::TRAILING:
  case shared::WIDTH:
  case shared::CENTER_X:
  case shared::LEFT_MARGIN:
  case shared::RIGHT_MARGIN:
  case shared::LEADING_MARGIN:
  case shared::TRAILING_MARGIN:
  case shared::CENTER_X_WITHIN_MARGINS:
    return true;
  default:
    return false;
  }
}

bool isEdge(shared::Attribute attribute) {
  return attribute == shared::LEFT || attribute == shared::RIGHT ||
         attribute == shared::LEADING || attribute == shared::TRAILING ||
         attribute == shared::TOP || attribute == shared::BOTTOM;
}

namespace {

// The frame of 'item' in the coordinates of 'view' around it. A safe area
// without a frame of its own counts as a point at the origin of its view, as
// measured; other guides are not measured.
bool getItemFrame(const document::Node &item, const document::Node &view,
                  const nib::Builder &builder, nib::Rect &rect,
                  Exactness &place, Exactness &size) {
  rect = nib::Rect();
  if (!getPlace(item, view, builder, rect.x, rect.y, &place))
    return false;
  if (getGuideView(item))
    return false; // not measured
  if (item.getName() == "viewLayoutGuide") {
    return item.getKey() == "safeArea" && item.getChildren().empty();
  }
  const nib::Rect *frame = builder.getPass().frames.find(item);
  if (!frame)
    return false;
  rect.width = frame->width;
  rect.height = frame->height;
  size.x = isExactValue(frame->width);
  size.y = isExactValue(frame->height);
  return true;
}

// Whether the two attributes are opposite edges, as for a space between
// items. Others align the items.
bool isSpace(shared::Attribute a, shared::Attribute b) {
  const auto side = [](shared::Attribute attribute) {
    switch (attribute) {
    case shared::LEFT:
    case shared::LEADING:
    case shared::LEFT_MARGIN:
    case shared::LEADING_MARGIN:
      return 1;
    case shared::RIGHT:
    case shared::TRAILING:
    case shared::RIGHT_MARGIN:
    case shared::TRAILING_MARGIN:
      return -1;
    case shared::TOP:
    case shared::TOP_MARGIN:
      return 2;
    case shared::BOTTOM:
    case shared::BOTTOM_MARGIN:
      return -2;
    default:
      return 0;
    }
  };
  return side(a) && side(a) == -side(b);
}

// Where 'attribute' of an item with 'frame' is; for a dimension, where the
// item starts. False for margins and baselines, whose place is not known.
bool getAnchor(const nib::Rect &frame, shared::Attribute attribute,
               double &at) {
  switch (attribute) {
  case shared::LEFT:
  case shared::LEADING:
  case shared::WIDTH:
    at = frame.x;
    return true;
  case shared::RIGHT:
  case shared::TRAILING:
    at = frame.x + frame.width;
    return true;
  case shared::CENTER_X:
    at = frame.x + frame.width / 2;
    return true;
  case shared::TOP:
  case shared::HEIGHT:
    at = frame.y;
    return true;
  case shared::BOTTOM:
    at = frame.y + frame.height;
    return true;
  case shared::CENTER_Y:
    at = frame.y + frame.height / 2;
    return true;
  default:
    return false;
  }
}

// Whether the anchor of 'attribute' is a sum with the width or height.
bool isFarAnchor(shared::Attribute attribute) {
  return attribute == shared::RIGHT || attribute == shared::TRAILING ||
         attribute == shared::CENTER_X || attribute == shared::BOTTOM ||
         attribute == shared::CENTER_Y;
}

// Apple's ibtool rounds an anchor down to a whole point. False where it is so
// close to one that the rounding of the sums can decide: 'exact' is false for
// fractions such as 0.83, which Apple's tool can put below the point that
// they meet here.
bool roundAnchor(double &at, bool exact) {
  const double nearest = std::round(at);
  if ((at != nearest || !exact) &&
      std::fabs(at - nearest) <= 1e-6 * std::max(1.0, std::fabs(at)))
    return false;
  at = std::floor(at);
  return true;
}

// Where the line of a constraint is across its direction: in the middle of the
// narrower item, of the first one if both are as wide there. False where they
// differ by so little that Apple's tool can take them as equal: below 0.1 it
// did not always tell them apart.
bool getMiddle(double start, double size, double otherStart, double otherSize,
               double &at) {
  at = otherSize < size ? otherStart + otherSize / 2 : start + size / 2;
  return size == otherSize || std::fabs(size - otherSize) >= 0.5;
}

} // unnamed namespace

// The line of a constraint between two items. A space and a dimension go from
// anchor to anchor, and so does an alignment with a constant, between the
// anchors in whole points of the view that owns the constraint. Otherwise, and
// where those meet, the line spans both items across the direction of the
// attributes. Neither a right-to-left direction nor a height that the archive
// enlarges changes the frames that count.
//
// The line starts at the lower anchor, in the middle across as getMiddle() has
// it, or where it spans both items at the anchor of the first one and at the
// lower of their edges. An alignment without a constant of anything but one
// edge at both items has no known start where the anchors do not meet.
void measureLine(Entry &entry, const document::Node &holder,
             const nib::Builder &builder) {
  const shared::Attribute first = entry.constraint.firstAttribute;
  const shared::Attribute second = entry.constraint.secondAttribute;
  nib::Rect a;
  nib::Rect &b = entry.otherFrame;
  Exactness placeA = {true, true}, placeB = {true, true};
  Exactness sizeA = {true, true}, sizeB = {true, true};
  // Neither item is the holder here, so the group is the first one. The line
  // of a center within margins is not measured.
  const auto isWithin = [](shared::Attribute attribute) {
    return attribute == shared::CENTER_X_WITHIN_MARGINS ||
           attribute == shared::CENTER_Y_WITHIN_MARGINS;
  };
  if (entry.symbolic || isWithin(first) || isWithin(second) ||
      !getItemFrame(*entry.first, holder, builder, a, placeA, sizeA) ||
      !getItemFrame(*entry.second, holder, builder, b, placeB, sizeB))
    return;
  const bool dimension =
      first == shared::WIDTH || first == shared::HEIGHT;
  const bool anchored =
      dimension || isSpace(first, second) || entry.constraint.constant != 0;
  double from = 0, to = 0;
  const bool known = getAnchor(a, first, from) &&
                     getAnchor(b, dimension ? first : second, to);
  const bool horizontal = isHorizontal(first);
  // Whether the anchors along the line and the places across it are exact.
  const bool alongA = (horizontal ? placeA.x : placeA.y) &&
                      (!isFarAnchor(first) ||
                       (horizontal ? sizeA.x : sizeA.y));
  const bool alongB = (horizontal ? placeB.x : placeB.y) &&
                      (!isFarAnchor(dimension ? first : second) ||
                       (horizontal ? sizeB.x : sizeB.y));
  const bool acrossA =
      horizontal ? placeA.y && sizeA.y : placeA.x && sizeA.x;
  const bool acrossB =
      horizontal ? placeB.y && sizeB.y : placeB.x && sizeB.x;
  // A miss of any size moves the start.
  const bool meeting = known && from == to && alongA && alongB;
  const bool rounded = known && roundAnchor(from, alongA) &&
                       roundAnchor(to, alongB);
  if (anchored && !rounded)
    return;
  double length = anchored ? std::fabs(from - to) : 0;
  double along = std::min(from, to), across = 0;
  entry.anchored = length != 0;
  if (length != 0) {
    // The middle of the first item is computed alike for every other one.
    entry.startOfFirst =
        horizontal ? b.height >= a.height : b.width >= a.width;
    entry.exactStart = entry.startOfFirst ? acrossA : acrossB;
    entry.placed =
        horizontal ? getMiddle(a.y, a.height, b.y, b.height, across)
                   : getMiddle(a.x, a.width, b.x, b.width, across);
  } else {
    across = horizontal ? std::min(a.y, b.y) : std::min(a.x, b.x);
    length = (horizontal ? std::max(a.y + a.height, b.y + b.height)
                         : std::max(a.x + a.width, b.x + b.width)) -
             across;
    along = from;
    entry.rough = !acrossA || !acrossB;
    entry.startOfFirst = (horizontal ? a.y <= b.y : a.x <= b.x);
    entry.exactStart = entry.startOfFirst ? acrossA : acrossB;
    // An edge at both items starts at that of the first one, met or not.
    const bool edges = first == second && isEdge(first);
    entry.placed = rounded && (anchored || meeting || edges);
  }
  // Of the two directions only dimensions were measured together.
  if (!dimension && horizontal != isHorizontal(second))
    entry.placed = false;
  entry.length = length;
  entry.measured = std::isfinite(length);
  entry.lineX = horizontal ? along : across;
  entry.lineY = horizontal ? across : along;
}

} // namespace uikit
