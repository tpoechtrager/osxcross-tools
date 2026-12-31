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

// NSSegmentedControl, its cell and the segments, which have no numbers of
// their own.

#include "appkit/elements.h"

#include <string>
#include <vector>

#include "appkit/controls.h"
#include "appkit/fonts.h"
#include "appkit/images.h"
#include "nib/localized-text.h"

namespace appkit {

namespace {

// Bit of NSCellFlags of a control with a border.
const uint32_t Bordered = 0x800000;

// From this macOS on, a momentary control keeps the number of the segment
// that the document selects.
const target::Version MomentaryKeepsSelection(15, 0);

enum Tracking { SELECT_ONE, SELECT_ANY, MOMENTARY };

struct Segment {
  resources::Object *object;
  bool selected;
};

// A text of a segment that is translated, under a name with its position.
resources::Object *makeSegmentText(const document::Node &cell,
                                   const char *list, size_t position,
                                   const std::string &text,
                                   nib::Builder &builder) {
  if (text.empty())
    return builder.getGraph().text("NSString", text);
  const std::string key = list + ("[" + std::to_string(position) + "]");
  return nib::makeLocalizedText(builder, cell, key.c_str(), text);
}

Segment makeSegment(document::Reader &segment, const document::Node &cell,
                    size_t position, bool labels, nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *object = graph.make("NSSegmentItem", "NSSegmentItem");
  if (segment.has("width")) {
    const double width = segment.number("width", 0);
    if (width <= 0)
      segment.refuse("width");
    object->setNumber("NSSegmentItemWidth", width);
  }
  if (segment.has("image")) {
    bool symbol = false;
    if (segment.has("catalog")) {
      segment.expect("catalog", "system");
      symbol = true;
    }
    object->setObject("NSSegmentItemImage",
                      makeImage(segment, segment.text("image", ""), builder,
                                symbol));
  }
  // <nil key="label"/> gives no label, unless another segment has a text:
  // then an empty one.
  const document::Node *none = segment.child("nil", "label");
  if (none) {
    document::Reader(*none, builder.getPass().problems);
    if (segment.has("label"))
      segment.refuse("label");
  }
  if (!none || labels)
    object->setObject("NSSegmentItemLabel",
                      makeSegmentText(cell, "ibShadowedLabels", position,
                                      segment.text("label", ""), builder));
  if (segment.has("toolTip")) {
    const std::string tip = segment.text("toolTip", "");
    if (tip.empty())
      segment.refuse("toolTip");
    object->setObject("NSSegmentItemTooltip",
                      makeSegmentText(cell, "ibShadowedToolTips", position,
                                      tip, builder));
  }
  if (const int64_t tag = segment.integer("tag", 0))
    object->setInteger("NSSegmentItemTag", tag);
  if (!segment.flag("enabled", true))
    object->setBoolean("NSSegmentItemDisabled", true);
  const document::Choice scalings[] = {{"proportionallyDown", 0},
                                       {"axesIndependently", 1},
                                       {"none", 2},
                                       {"proportionallyUpOrDown", 3},
                                       {nullptr, 0}};
  object->setInteger("NSSegmentItemImageScaling",
                     segment.choice("imageScaling", scalings, 0));
  return {object, segment.flag("selected", false)};
}

// The list of segments and which of them is selected.
void fillSegments(document::Reader &cell, resources::Object &object,
                  int64_t tracking, nib::Builder &builder) {
  std::vector<Segment> segments;
  if (const document::Node *list = cell.child("segments", "")) {
    document::Problems &problems = builder.getPass().problems;
    document::Reader reader(*list, problems);
    bool labels = false;
    for (const document::Node *child : list->getChildren())
      for (const auto &attribute : child->getAttributes())
        if (attribute.first == "label" && !attribute.second.empty())
          labels = true;
    for (const document::Node *child : list->getChildren()) {
      if (child->getName() != "segment")
        continue;
      document::Reader segment(*child, problems);
      segments.push_back(makeSegment(segment, cell.getNode(), segments.size(),
                                     labels, builder));
    }
  }

  int64_t last = -1;
  for (size_t i = 0; i < segments.size(); ++i)
    if (segments[i].selected)
      last = static_cast<int64_t>(i);
  if (!segments.empty()) {
    resources::Object *items = builder.getGraph().list("NSMutableArray");
    for (size_t i = 0; i < segments.size(); ++i) {
      const bool selected =
          segments[i].selected &&
          (tracking == SELECT_ANY ||
           (tracking == SELECT_ONE && static_cast<int64_t>(i) == last));
      if (selected)
        segments[i].object->setBoolean("NSSegmentItemSelected", true);
      items->append(segments[i].object);
    }
    object.setObject("NSSegmentImages", items);
  }
  if (tracking == MOMENTARY &&
      builder.getPass().target.deployment < MomentaryKeepsSelection)
    last = -1;
  if (last)
    object.setInteger("NSSelectedSegment", last);
}

} // unnamed namespace

void fillSegmentedControl(document::Reader &reader, resources::Object &object,
                          nib::Builder &builder) {
  const CellLook *cell =
      compileCell(reader, object, "segmentedCell", builder);
  if (!cell)
    return;
  const ViewClass view = {0, 250, 750, true};
  fillControlKeys(reader, object, *cell, view, builder);
  fillIdentifier(reader, object, "segmentedCell", builder);
}

void fillSegmentedCell(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder) {
  Flags flags(CellAlways), flags2;
  CellLook &look = readCell(reader, builder, /*largeSize=*/true);
  const CellValues &values = look.values;
  setCellBits(values, flags, flags2);
  readCellFlags(reader, flags, flags2);
  bool bordered = false;
  if (reader.has("borderStyle")) {
    reader.expect("borderStyle", "border");
    bordered = true;
  }
  flags.set(Bordered, bordered);

  object.setInteger("NSCellFlags", flags.value());
  object.setInteger("NSCellFlags2", flags2.value());
  setLargeSize(object, values);
  object.setObject("NSSupport", readFont(reader, 0, builder));
  object.setObject("NSControlView", builder.getParent(reader.getNode()));
  if (!bordered)
    object.setBoolean("NSIsNotBordered", true);
  const document::Choice trackings[] = {{"selectOne", SELECT_ONE},
                                        {"selectAny", SELECT_ANY},
                                        {"momentary", MOMENTARY},
                                        {nullptr, 0}};
  const int64_t tracking =
      reader.choice("trackingMode", trackings, SELECT_ONE);
  fillSegments(reader, object, tracking, builder);
  if (tracking != SELECT_ONE)
    object.setInteger("NSTrackingMode", tracking);
  // "automatic" is written as "rounded".
  const document::Choice styles[] = {
      {"automatic", 1},      {"rounded", 1},     {"texturedRounded", 2},
      {"roundRect", 3},      {"texturedSquare", 4}, {"capsule", 5},
      {"smallSquare", 6},    {"separated", 9},   {nullptr, 0}};
  const int64_t style = reader.choice("style", styles, 1);
  if (style == 9)
    object.setInteger("NSSegmentStyleSeparated", 1);
  object.setInteger("NSSegmentStyle", style);
  const document::Choice distributions[] = {{"fit", 0},
                                            {"fill", 1},
                                            {"fillEqually", 2},
                                            {"fillProportionally", 3},
                                            {nullptr, 0}};
  object.setInteger("NSSegmentDistribution",
                    reader.choice("segmentDistribution", distributions, 0));
}

} // namespace appkit
