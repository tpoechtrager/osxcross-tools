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

namespace {

// The frame of 'item' in the coordinates of 'view' around it. A safe area
// without a frame of its own counts as a point at the origin of its view, as
// measured; other guides are not measured.
bool getItemFrame(const document::Node &item, const document::Node &view,
                  const nib::Builder &builder, nib::Rect &rect) {
  rect = nib::Rect();
  if (!getPlace(item, view, builder, rect.x, rect.y))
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
  return true;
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

// Apple's ibtool rounds an anchor down to a whole point. False where it is so
// close to one that the rounding of the sums here can decide.
bool roundAnchor(double &at) {
  const double nearest = std::round(at);
  if (at != nearest &&
      std::fabs(at - nearest) <= 1e-6 * std::max(1.0, std::fabs(at)))
    return false;
  at = std::floor(at);
  return true;
}

} // unnamed namespace

// The length of the line of a constraint between two items. A space and a
// dimension go from anchor to anchor, and so does an alignment with a
// constant, between the anchors in whole points of the view that owns the
// constraint. Otherwise, and where those meet, the line spans both items
// across the direction of the attributes. Neither a right-to-left direction
// nor a height that the archive enlarges changes the frames that count.
void measureLine(Entry &entry, const document::Node &holder,
             const nib::Builder &builder) {
  const shared::Attribute first = entry.constraint.firstAttribute;
  const shared::Attribute second = entry.constraint.secondAttribute;
  nib::Rect a;
  nib::Rect &b = entry.otherFrame;
  // Neither item is the holder here, so the group is the first one. The line
  // of a center within margins is not measured.
  const auto isWithin = [](shared::Attribute attribute) {
    return attribute == shared::CENTER_X_WITHIN_MARGINS ||
           attribute == shared::CENTER_Y_WITHIN_MARGINS;
  };
  if (entry.symbolic || isWithin(first) || isWithin(second) ||
      !getItemFrame(*entry.first, holder, builder, a) ||
      !getItemFrame(*entry.second, holder, builder, b))
    return;
  const bool dimension =
      first == shared::WIDTH || first == shared::HEIGHT;
  double own = 0;
  if (dimension || isSpace(first, second) || entry.constraint.constant != 0) {
    double from = 0, to = 0;
    if (!getAnchor(a, first, from) ||
        !getAnchor(b, dimension ? first : second, to) || !roundAnchor(from) ||
        !roundAnchor(to))
      return;
    own = std::fabs(from - to);
  }
  if (own == 0)
    own = isHorizontal(first)
              ? std::max(a.y + a.height, b.y + b.height) - std::min(a.y, b.y)
              : std::max(a.x + a.width, b.x + b.width) - std::min(a.x, b.x);
  entry.length = own;
  entry.measured = std::isfinite(own);
}

} // namespace uikit
