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

// NSSplitView. Measured on macOS 27.3.

#include <cmath>
#include <set>
#include <string>
#include <vector>

#include "appkit/elements.h"
#include "appkit/views.h"

namespace appkit {

namespace {

// The priority that is not written, and the highest one, as floats. Apple's
// ibtool crashes on higher ones and on ones that are not above 0.
const float UsualPriority = 250;
const float HighestPriority = 1000;

const document::Choice Styles[] = {
    {"thick", 1}, {"thin", 2}, {"paneSplitter", 3}, {nullptr, 0}};

// The width of the divider of each style.
double getDividerWidth(int64_t style) {
  return style == 2 ? 1 : style == 3 ? 10 : 9;
}

// The views that were measured in a split view.
bool isPaneElement(const std::string &name) {
  return name == "box" || name == "customView" || name == "scrollView" ||
         name == "splitView" || name == "view" || name == "visualEffectView";
}

bool isWhole(double value) { return std::floor(value) == value; }

// Apple's ibtool lays the panes out like the split view itself does. Only
// panes that already are where that puts them keep their frames: of whole
// numbers, one after the other with a divider between them, and as wide as
// the split view.
bool fill(const document::Node &node,
          const std::vector<const document::Node *> &panes, bool vertical,
          double divider, const nib::Frames &frames) {
  if (panes.empty())
    return true;
  const nib::Rect *split = frames.find(node);
  if (!split)
    return false;
  const double across = vertical ? split->height : split->width;
  double at = 0;
  for (const document::Node *pane : panes) {
    const nib::Rect *frame = frames.find(*pane);
    if (!frame)
      return false;
    const double start = vertical ? frame->x : frame->y;
    const double side = vertical ? frame->y : frame->x;
    const double length = vertical ? frame->width : frame->height;
    const double other = vertical ? frame->height : frame->width;
    if (start != at || side != 0 || other != across || length < 0 ||
        !isWhole(length))
      return false;
    at += length + divider;
  }
  return at - divider == (vertical ? split->width : split->height);
}

// Whether the constraints of a split view place it along 'vertical', the axis
// its dividers divide, without giving its size there. Apple's ibtool then
// writes other masks for the panes below macOS 15.0, and after loading the
// split view has no size. Only a size of its own, one taken from the view
// above and both edges at that view are counted as giving it.
bool isPlacedWithoutSize(const document::Node &split, bool vertical) {
  const std::string *id = document::findValue(split, "id");
  const document::Node *above = getViewAbove(split);
  if (isTranslated(split) || !id || !above)
    return false;
  const std::string *aboveId = document::findValue(*above, "id");
  const std::set<std::string> along =
      vertical ? std::set<std::string>{"leading", "trailing", "left",
                                       "right", "centerX", "width"}
               : std::set<std::string>{"top", "bottom", "centerY", "height",
                                       "baseline", "firstBaseline"};
  const std::string size = vertical ? "width" : "height";
  bool placed = false, sized = false;
  std::set<std::string> edges;
  for (const document::Node *owner = &split; owner;
       owner = getViewAbove(*owner))
    for (const document::Node *list : owner->getChildren()) {
      if (list->getName() != "constraints")
        continue;
      for (const document::Node *constraint : list->getChildren()) {
        const auto value = [&](const char *key, const std::string &absent) {
          const std::string *found = document::findValue(*constraint, key);
          return found ? *found : absent;
        };
        if (value("placeholder", "NO") == "YES")
          continue;
        const std::string own =
            document::findValue(*owner, "id")
                ? *document::findValue(*owner, "id")
                : std::string();
        const std::string first = value("firstItem", own);
        const std::string second = value("secondItem", "");
        const std::string firstAttribute = value("firstAttribute", "");
        const std::string secondAttribute = value("secondAttribute", "");
        const bool isFirst = first == *id, isSecond = second == *id;
        if (!(isFirst && along.count(firstAttribute)) &&
            !(isSecond && along.count(secondAttribute)))
          continue;
        placed = true;
        if (value("relation", "equal") != "equal" ||
            value("priority", "1000") != "1000")
          continue;
        const std::string &other = isFirst ? second : first;
        if (isFirst && second.empty() && firstAttribute == size)
          sized = true;
        else if (aboveId && other == *aboveId &&
                 firstAttribute == secondAttribute) {
          if (firstAttribute == size)
            sized = true;
          else if (firstAttribute == "leading" || firstAttribute == "left" ||
                   firstAttribute == "top")
            edges.insert("start");
          else if (firstAttribute == "trailing" || firstAttribute == "right" ||
                   firstAttribute == "bottom")
            edges.insert("end");
        }
      }
    }
  return placed && !sized && edges.size() < 2;
}

// The holding priorities other than the usual one, by the index of the pane.
void addPriorities(document::Reader &reader, resources::Object &object,
                   size_t panes, nib::Builder &builder) {
  const document::Node *list = reader.child("holdingPriorities", "");
  std::vector<const document::Node *> values;
  if (list) {
    document::Reader priorities(*list, builder.getPass().problems);
    for (const document::Node *node : list->getChildren())
      values.push_back(node);
  }
  // Apple's ibtool crashes on another number of them.
  if (values.size() != panes) {
    reader.refuseElement("without one holding priority for each view is not "
                         "supported");
    return;
  }
  resources::Graph &graph = builder.getGraph();
  resources::Object *priorities = nullptr;
  for (size_t i = 0; i < values.size(); ++i) {
    document::Reader value(*values[i], builder.getPass().problems);
    // Without a value, Apple's ibtool fails.
    const bool real = values[i]->getName() == "real" && value.has("value");
    const double given = value.number("value", UsualPriority);
    // The double first: the conversion of one out of the range of a float is
    // not defined.
    float priority = 0;
    if (given > 0 && given < HighestPriority + 1)
      priority = static_cast<float>(given);
    if (!real || !(priority > 0) || priority > HighestPriority) {
      value.refuseElement("is not supported here");
      continue;
    }
    // From macOS 15.0 on, Apple's ibtool leaves out only exactly the usual
    // one, not one that becomes it as a float.
    if (builder.getViewTarget() >= target::Version(15, 0)
            ? given == UsualPriority
            : priority == UsualPriority)
      continue;
    if (!priorities)
      priorities = graph.dictionary("NSMutableDictionary");
    priorities->append(graph.integer(static_cast<int64_t>(i)),
                       graph.real(priority));
  }
  if (priorities)
    object.setObject("NSHoldingPriorities", priorities);
}

} // unnamed namespace

void fillSplitView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  const ViewClass view = {readFocusRing(reader), 250, 250, false};
  fillViewKeys(reader, object, view, builder);
  // A split view with a layer of its own has this like the views in one. One
  // in a split view gets it below, with the other views of that one. Below
  // macOS 15.0, a storyboard has it for neither, but for the views of a split
  // view that does not arrange all of them.
  const document::Node *above = getViewAbove(node);
  // With clipsToBounds="YES" the view has it already.
  if (!builder.isOldStoryboard() && reader.flag("wantsLayer", false) &&
      !reader.flag("clipsToBounds", false) &&
      !(above && above->getName() == "splitView"))
    object.setBoolean("NSViewClipsToBoundsKeyName", true);

  const bool vertical = reader.flag("vertical", false);
  const bool clipsPanes = !builder.isOldStoryboard() ||
                          !reader.flag("arrangesAllSubviews", true);
  const int64_t style = reader.choice("dividerStyle", Styles, 1);
  const std::vector<const document::Node *> panes = getViewsBelow(node);
  if (!fill(node, panes, vertical, getDividerWidth(style),
            builder.getPass().frames))
    reader.refuseElement("with views that do not fill it is not supported");
  if (builder.getViewTarget() < target::Version(15, 0) &&
      isPlacedWithoutSize(node, vertical))
    reader.refuseElement("placed by constraints that do not give its size "
                         "is not supported below macOS 15.0");
  for (const document::Node *pane : panes) {
    document::Reader given(*pane, builder.getPass().problems);
    if (!isPaneElement(pane->getName()))
      given.refuseElement("in a split view is not supported");
    else if (given.flag("hidden", false))
      reader.refuseElement("with a hidden view is not supported");
    // Apple's ibtool sets this on every view of a split view, as a view with
    // clipsToBounds="YES" has it already.
    else if (resources::Object *below = builder.findObject(*pane)) {
      const std::string *clips = document::findValue(*pane, "clipsToBounds");
      if (clipsPanes && (!clips || *clips != "YES"))
        below->setBoolean("NSViewClipsToBoundsKeyName", true);
    }
  }

  resources::Graph &graph = builder.getGraph();
  if (vertical)
    object.setBoolean("NSIsVertical", true);
  if (style != 1)
    object.setInteger("NSDividerStyle", style);
  if (reader.has("autosaveName"))
    object.setObject(
        "NSAutosaveName",
        graph.text("NSString", reader.text("autosaveName", "")));
  if (!reader.flag("arrangesAllSubviews", true)) {
    if (panes.empty())
      reader.refuse("arrangesAllSubviews");
    resources::Object *arranged = graph.list("NSMutableArray");
    for (const document::Node *pane : panes)
      if (resources::Object *view = builder.findObject(*pane))
        arranged->append(view);
    object.setObject("NSArrangedSubviews", arranged);
    object.setBoolean("NSDoesNotArrangeAllSubviews", true);
  }
  addPriorities(reader, object, panes.size(), builder);
}

} // namespace appkit
