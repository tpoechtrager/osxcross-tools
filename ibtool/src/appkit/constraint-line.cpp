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

// The line of a constraint between two items, which Apple's editor draws and
// which orders two constraints that have the same key. Measured with random
// views and constraints on macOS 27.3 (Xcode 27.3). The tool counts as a
// flipped view does, with the origin at the top left, although the frames of
// the document have it at the bottom left.
//
// The items count with their alignment rectangles, which are their frames but
// for labels. A space (opposite edges) and a size go from anchor to anchor,
// and so does an alignment with a constant, between the anchors in whole
// points of the view that owns the constraint, rounded down in the
// coordinates of the document. Otherwise, and where those meet, the line spans
// both items across the direction of the attributes.
//
// The line starts at the lower anchor, in the middle across of the narrower
// item (the first one if both are as wide), or where it spans both items at
// the anchor of the first one and at the lower of their edges. An alignment
// without a constant of anything but one edge at both items has no known start
// where the anchors do not meet.

#include "appkit/constraint-order.h"
#include "appkit/views.h"

#include <algorithm>
#include <cmath>

namespace appkit {

namespace {

bool isExact(double value) { return value * 256 == std::floor(value * 256); }

// Whether the sums of a place or size along an axis have no rounding.
struct Exactness {
  bool x, y;
};

// How far the alignment rectangle of 'item' is inside of its frame at both
// sides. Only a text field without border and background has one; -1 for an
// element that was not measured.
double getInset(const document::Node &item) {
  const std::string &name = item.getName();
  for (const char *same :
       {"box", "button", "customView", "imageView", "popUpButton",
        "progressIndicator", "scrollView", "segmentedControl", "slider",
        "stackView", "visualEffectView"})
    if (name == same)
      return 0;
  if (name != "textField")
    return -1;
  const document::Node *cell =
      document::findChild(item, "textFieldCell", "cell");
  if (!cell)
    return -1;
  const std::string *background =
      document::findValue(*cell, "drawsBackground");
  return document::findValue(*cell, "borderStyle") ||
                 (background && *background == "YES")
             ? 0
             : 2;
}

// Whether the frame of 'item' counts from the corner of 'above' as it is.
bool hasPlainFrames(const document::Node &above, const document::Node &item) {
  const std::string &name = above.getName();
  return name == "customView" || name == "view" ||
         name == "visualEffectView" ||
         (name == "box" && item.getName() == "view");
}

// The alignment rectangle of 'item' as seen from 'view' around it, with the
// origin at the top left. Only items in views and custom views were measured.
bool getItemFrame(const document::Node &item, const document::Node &view,
                  const nib::Frames &frames, nib::Rect &rect, Exactness &place,
                  Exactness &size) {
  const nib::Rect *own = frames.find(item);
  const double inset = getInset(item);
  if (!own || inset < 0)
    return false;
  if (!isBounded(own->width) || !isBounded(own->height))
    return false;
  rect = nib::Rect{inset, 0, own->width - 2 * inset, own->height};
  place = {true, true};
  size = {isExact(own->width), isExact(own->height)};
  for (const document::Node *at = &item; at != &view;) {
    const document::Node *above = getViewAbove(*at);
    const nib::Rect *frame = frames.find(*at);
    const nib::Rect *outer = above ? frames.find(*above) : nullptr;
    // A box has its content view between it and its views.
    if (!frame || !outer || !hasPlainFrames(*above, *at) ||
        !isBounded(frame->x) || !isBounded(frame->y) ||
        !isBounded(frame->height) || !isBounded(outer->height))
      return false;
    rect.x += frame->x;
    rect.y += outer->height - frame->y - frame->height;
    if (!isBounded(rect.x) || !isBounded(rect.y))
      return false;
    place.x = place.x && isExact(frame->x);
    place.y = place.y && isExact(outer->height) && isExact(frame->y) &&
              isExact(frame->height);
    at = above;
  }
  return true;
}

// Where 'attribute' of an item with 'frame' is; for a size, where the item
// starts. False for baselines, whose place is not known.
bool getAnchor(const nib::Rect &frame, shared::Attribute attribute,
               double &at) {
  using namespace shared;
  switch (attribute) {
  case LEFT:
  case LEADING:
  case WIDTH:
    at = frame.x;
    return true;
  case RIGHT:
  case TRAILING:
    at = frame.x + frame.width;
    return true;
  case CENTER_X:
    at = frame.x + frame.width / 2;
    return true;
  case TOP:
  case HEIGHT:
    at = frame.y;
    return true;
  case BOTTOM:
    at = frame.y + frame.height;
    return true;
  case CENTER_Y:
    at = frame.y + frame.height / 2;
    return true;
  default:
    return false;
  }
}

// Whether the anchor of 'attribute' is a sum with the width or height.
bool isFarAnchor(shared::Attribute attribute) {
  using namespace shared;
  return attribute == RIGHT || attribute == TRAILING ||
         attribute == CENTER_X || attribute == BOTTOM || attribute == CENTER_Y;
}

// Apple's ibtool rounds an anchor down to a whole point, from top to bottom in
// the coordinates of the document: 'height' is then that of the view, else 0.
// False where it is so close to a point that the rounding of the sums can
// decide.
bool roundAnchor(double &at, bool exact, double height) {
  if (height)
    at = height - at;
  const double nearest = std::round(at);
  if ((at != nearest || !exact) &&
      std::fabs(at - nearest) <= 1e-6 * std::max(1.0, std::fabs(at)))
    return false;
  at = std::floor(at);
  if (height)
    at = height - at;
  return true;
}

// Where the line is across its direction: in the middle of the narrower item.
// False where the sizes differ by so little that Apple's tool can take them as
// equal.
bool getMiddle(double start, double size, double otherStart, double otherSize,
               double &at) {
  at = otherSize < size ? otherStart + otherSize / 2 : start + size / 2;
  return size == otherSize || std::fabs(size - otherSize) >= 0.5;
}

} // unnamed namespace

// Whether the two attributes are opposite edges, as for a space between
// items. Others align the items.
bool isSpace(shared::Attribute a, shared::Attribute b) {
  using namespace shared;
  const auto side = [](Attribute attribute) {
    switch (attribute) {
    case LEFT:
    case LEADING:
      return 1;
    case RIGHT:
    case TRAILING:
      return -1;
    case TOP:
      return 2;
    case BOTTOM:
      return -2;
    default:
      return 0;
    }
  };
  return side(a) && side(a) == -side(b);
}

void measureLine(Entry &entry, const document::Node &view,
                 const nib::Frames &frames) {
  Line &line = entry.line;
  const shared::Attribute first = entry.constraint.firstAttribute;
  const shared::Attribute second = entry.constraint.secondAttribute;
  nib::Rect a;
  nib::Rect &b = line.other;
  Exactness placeA, placeB, sizeA, sizeB;
  // A symbolic constant was measured between opposite edges.
  if ((entry.symbolic && !isSpace(first, second)) ||
      !getItemFrame(*entry.first, view, frames, a, placeA, sizeA) ||
      !getItemFrame(*entry.second, view, frames, b, placeB, sizeB))
    return;
  const bool dimension = first == shared::WIDTH || first == shared::HEIGHT;
  const bool horizontal = isHorizontal(first);
  const bool anchored =
      dimension || isSpace(first, second) || entry.constraint.constant != 0;
  double from = 0, to = 0;
  const bool known = getAnchor(a, first, from) &&
                     getAnchor(b, dimension ? first : second, to);
  // Whether the anchors along the line and the places across it are exact.
  const bool alongA =
      (horizontal ? placeA.x : placeA.y) &&
      (!isFarAnchor(first) || (horizontal ? sizeA.x : sizeA.y));
  const bool alongB = (horizontal ? placeB.x : placeB.y) &&
                      (!isFarAnchor(dimension ? first : second) ||
                       (horizontal ? sizeB.x : sizeB.y));
  const bool acrossA = horizontal ? placeA.y && sizeA.y : placeA.x && sizeA.x;
  const bool acrossB = horizontal ? placeB.y && sizeB.y : placeB.x && sizeB.x;
  // A miss of any size moves the start.
  const bool meeting = known && from == to && alongA && alongB;
  const double height = horizontal ? 0 : frames.find(view)->height;
  if (!isBounded(height))
    return;
  const bool rounded = known && roundAnchor(from, alongA, height) &&
                       roundAnchor(to, alongB, height);
  if (anchored && !rounded)
    return;
  double length = anchored ? std::fabs(from - to) : 0;
  double along = std::min(from, to), across = 0;
  line.anchored = length != 0;
  if (length != 0) {
    // The middle of the first item is computed alike for every other one.
    line.startOfFirst = horizontal ? b.height >= a.height : b.width >= a.width;
    line.exactStart = line.startOfFirst ? acrossA : acrossB;
    line.placed = horizontal
                      ? getMiddle(a.y, a.height, b.y, b.height, across)
                      : getMiddle(a.x, a.width, b.x, b.width, across);
  } else {
    across = horizontal ? std::min(a.y, b.y) : std::min(a.x, b.x);
    length = (horizontal ? std::max(a.y + a.height, b.y + b.height)
                         : std::max(a.x + a.width, b.x + b.width)) -
             across;
    along = from;
    line.rough = !acrossA || !acrossB;
    line.startOfFirst = horizontal ? a.y <= b.y : a.x <= b.x;
    line.exactStart = line.startOfFirst ? acrossA : acrossB;
    // An edge at both items starts at that of the first one, met or not.
    const bool edges = first == second && isEdge(first);
    line.placed = rounded && (anchored || meeting || edges);
  }
  // Of the two directions only sizes were measured together.
  if (!dimension && horizontal != isHorizontal(second))
    line.placed = false;
  line.length = length;
  line.measured = std::isfinite(length);
  line.x = horizontal ? along : across;
  line.y = horizontal ? across : along;
}

} // namespace appkit
