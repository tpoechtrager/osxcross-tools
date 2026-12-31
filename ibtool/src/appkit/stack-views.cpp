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

// NSStackView. Only one without views: one with them has lists of views and
// their spacings, which are not implemented. Measured on macOS 27.3.

#include <string>

#include "appkit/elements.h"
#include "appkit/views.h"

namespace appkit {

namespace {

const struct {
  const char *orientation, *alignment;
  int64_t value, secondary; // NSStackViewAlignment and SecondaryAlignment
} Alignments[] = {
    {"horizontal", "top", 3, 1},
    {"horizontal", "centerY", 10, 3},
    {"horizontal", "bottom", 4, 4},
    {"horizontal", "firstBaseline", 12, 2},
    {"horizontal", "baseline", 11, 5},
    {"vertical", "leading", 5, 1},
    {"vertical", "centerX", 9, 3},
    {"vertical", "trailing", 6, 4},
};

// Without the attribute Apple's ibtool writes the older form of a stack view,
// so all of these have to be given.
bool readRequired(document::Reader &reader, const char *name,
                  std::string &value) {
  if (!reader.has(name)) {
    reader.refuseElement(std::string("without ") + name +
                         " is not supported");
    return false;
  }
  value = reader.text(name, "");
  return true;
}

// A number of a stack view. Apple's ibtool writes what it gets; only the
// range that was measured is accepted.
double readMeasured(document::Reader &reader, const char *name, double missing,
                    double lowest, double highest) {
  const double value = reader.number(name, missing);
  if (value < lowest || value > highest)
    reader.refuse(name);
  return value;
}

double readPriority(document::Reader &reader, const char *name,
                    double missing) {
  return readMeasured(reader, name, missing, -1000, 100000);
}

// Whether the stack view is a subview of a content view that resizes with its
// window. In a window with another content view, Apple's ibtool changes the
// mask of that view.
bool isInResizingContent(const document::Node &node, nib::Builder &builder) {
  const document::Node *content = node.getParent()->getParent();
  if (!content || content->getKey() != "contentView")
    return false;
  for (const document::Node *child : content->getChildren()) {
    if (child->getName() != "autoresizingMask")
      continue;
    document::Reader mask(*child, builder.getPass().problems);
    return mask.flag("widthSizable", false) &&
           mask.flag("heightSizable", false);
  }
  return false;
}

} // unnamed namespace

void fillStackView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  const ViewClass view = {0, 250, 250, false};
  fillViewKeys(reader, object, view, builder);
  if (!isInResizingContent(reader.getNode(), builder))
    reader.refuseElement("outside of a content view that resizes with its "
                         "window is not supported");

  const document::Choice orientations[] = {
      {"horizontal", 0}, {"vertical", 1}, {nullptr, 0}};
  const int64_t orientation = reader.choice("orientation", orientations, 0);
  std::string alignment, horizontal, vertical, distribution;
  if (!readRequired(reader, "orientation", alignment) ||
      !readRequired(reader, "alignment", alignment) ||
      !readRequired(reader, "distribution", distribution) ||
      !readRequired(reader, "horizontalStackHuggingPriority", horizontal) ||
      !readRequired(reader, "verticalStackHuggingPriority", vertical))
    return;
  const document::Choice distributions[] = {
      {"fill", 0}, {"fillEqually", 1}, {nullptr, 0}};
  const int64_t filled = reader.choice("distribution", distributions, 0);
  const double hugging =
      readPriority(reader, "horizontalStackHuggingPriority", 0);
  // Which of the two goes where was not measured for different ones.
  if (readPriority(reader, "verticalStackHuggingPriority", 0) != hugging)
    reader.refuseElement("with two different hugging priorities is not "
                         "supported");

  bool known = false;
  for (const auto &entry : Alignments) {
    if (entry.orientation != std::string(orientation ? "vertical"
                                                     : "horizontal") ||
        entry.alignment != alignment)
      continue;
    object.setInteger("NSStackViewOrientation", orientation);
    object.setInteger("NSStackViewSecondaryAlignment", entry.secondary);
    object.setInteger("NSStackViewAlignment", entry.value);
    known = true;
  }
  if (!known) {
    reader.refuseElement("with this alignment is not supported");
    return;
  }
  object.setNumber(
      "NSStackViewVerticalClippingResistance",
      readPriority(reader, "verticalClippingResistancePriority",
                   1000));
  object.setNumber(
      "NSStackViewHorizontalClippingResistance",
      readPriority(reader, "horizontalClippingResistancePriority",
                   1000));
  object.setNumber("NSStackViewVerticalHugging", hugging);
  object.setNumber("NSStackViewHorizontalHugging", hugging);
  object.setNumber("NSStackViewSpacing",
                   readMeasured(reader, "spacing", 8, -5, 1000));
  object.setInteger("NSStackViewdistribution", filled);
  for (const char *edge : {"top", "left", "right", "bottom"})
    object.setNumber(std::string("NSStackViewEdgeInsets.") + edge, 0);
  object.setBoolean("NSStackViewDetachesHiddenViews",
                    reader.flag("detachesHiddenViews", false));
  object.setBoolean("NSStackViewHasFlatViewHierarchy", true);
}

} // namespace appkit
