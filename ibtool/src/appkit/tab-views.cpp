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

// NSTabView and its items. Measured on macOS 27.3.

#include <algorithm>
#include <string>
#include <vector>

#include "appkit/colors.h"
#include "appkit/elements.h"
#include "appkit/fonts.h"
#include "appkit/views.h"
#include "nib/localized-text.h"

namespace appkit {

namespace {

// NSTvFlags: the type, and from this bit on the size of the controls.
const uint32_t ControlSizeShift = 27;

const document::Choice Types[] = {{"topTabsBezelBorder", 0},
                                  {"leftTabsBezelBorder", 1},
                                  {"bottomTabsBezelBorder", 2},
                                  {"rightTabsBezelBorder", 3},
                                  {"noTabsBezelBorder", 4},
                                  {"noTabsLineBorder", 5},
                                  {"noTabsNoBorder", 6},
                                  {nullptr, 0}};
const document::Choice ControlSizes[] = {
    {"regular", 0}, {"small", 1}, {"mini", 2}, {"large", 3}, {nullptr, 0}};

// Where the selected view is: its origin, and how much narrower and lower
// than the tab view it is.
struct Content {
  double x, y, width, height;
};

// By type, then regular or large, small and mini controls.
const Content Contents[][3] = {
    {{10, 33, 20, 46}, {10, 29, 20, 42}, {10, 28, 20, 41}},
    {{32, 7, 42, 20}, {30, 7, 40, 20}, {28, 7, 38, 20}},
    {{10, 7, 20, 38}, {10, 7, 20, 36}, {10, 7, 20, 35}},
    {{10, 7, 41, 20}, {10, 7, 39, 20}, {10, 7, 38, 20}},
    {{10, 7, 20, 20}, {10, 7, 20, 20}, {10, 7, 20, 20}},
    {{1, 1, 2, 2}, {1, 1, 2, 2}, {1, 1, 2, 2}},
    {{0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}}};

// Below macOS 15.0, a view that is selected after the first one gets less room
// beside small or mini tabs: that much on the side of the tabs.
Content shrink(Content content, int64_t type, int64_t size) {
  const double by = size == 1 ? 4 : size == 2 ? 9 : 0;
  if (type == 0 || type == 2) {
    content.height -= by;
    if (type == 0)
      content.y -= by;
  } else if (type == 1 || type == 3) {
    content.width -= by;
    if (type == 1)
      content.x -= by;
  }
  return content;
}

// Apple's ibtool places the selected view itself and resizes what is in it,
// and it links the views in it to a loop for the keyboard. So the view has to
// be where the document says, and without views of its own.
bool isPlaced(const document::Node &tabView, const document::Node &view,
              const Content &content, nib::Builder &builder) {
  const nib::Rect *outer = builder.findFrame(tabView);
  const nib::Rect *inner = builder.findFrame(view);
  return outer && inner && inner->x == content.x && inner->y == content.y &&
         inner->width > 0 && inner->height > 0 &&
         inner->width == outer->width - content.width &&
         inner->height == outer->height - content.height;
}

// The item that is selected: the one of "initialItem", else the first one.
size_t readSelected(document::Reader &reader,
                    const std::vector<const document::Node *> &items) {
  const document::Node *initial = reader.reference("initialItem");
  if (!initial)
    return 0;
  const auto at = std::find(items.begin(), items.end(), initial);
  if (at == items.end()) {
    reader.refuse("initialItem");
    return 0;
  }
  return at - items.begin();
}

} // unnamed namespace

void fillTabViewItem(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const std::string identifier = reader.text("identifier", "");
  if (!identifier.empty())
    object.setObject("NSIdentifier", graph.text("NSString", identifier));
  const std::string label = reader.string("label", "");
  if (!label.empty())
    object.setObject("NSLabel",
                     nib::makeLocalizedText(builder, reader.getNode(), "label",
                                            label));
  object.setObject("NSColor",
                   makeSystemColor(reader, "controlColor", builder));
}

void fillTabView(document::Reader &reader, resources::Object &object,
                 nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  const ViewClass view = {readFocusRing(reader), 250, 250, false};
  fillViewKeys(reader, object, view, builder);

  const int64_t type = reader.choice("type", Types, 0);
  const int64_t size = reader.choice("controlSize", ControlSizes, 0);
  const Content &content = Contents[type][size == 3 ? 0 : size];
  const Content later =
      builder.getViewTarget() < target::Version(15, 0)
          ? shrink(content, type, size)
          : content;

  std::vector<const document::Node *> items;
  if (const document::Node *list = reader.child("tabViewItems", "")) {
    document::Reader given(*list, builder.getPass().problems);
    for (const document::Node *item : list->getChildren())
      items.push_back(item);
  }
  const size_t selected = readSelected(reader, items);
  const std::vector<const document::Node *> views = getSubviews(node);

  resources::Graph &graph = builder.getGraph();
  resources::Object *subviews = graph.list("NSMutableArray");
  resources::Object *list = graph.list("NSMutableArray");
  object.setObject("NSSubviews", subviews);
  object.setObject("NSTabViewItems", list);
  for (size_t i = 0; i < items.size(); ++i) {
    const document::Node &item = *items[i];
    builder.setParent(item, &object);
    resources::Object *entry =
        item.getName() == "tabViewItem" ? builder.compile(item) : nullptr;
    document::Reader parts(item, builder.getPass().problems);
    const document::Node *shown = parts.child("view", "view");
    if (!entry || !shown) {
      parts.refuseElement("without a view is not supported");
      continue;
    }
    builder.setParent(*shown, entry);
    // The first item is selected while the items are added, then the one of
    // "initialItem". Both views were shown.
    if (i == 0 || i == selected) {
      if (!getViewsBelow(*shown).empty())
        reader.refuseElement("with views in the view of its first or selected "
                             "item is not supported");
      else if (!isPlaced(node, *shown,
                         i == 0 ? content : later,
                         builder))
        reader.refuseElement("with a first or selected view of another frame "
                             "is not supported");
    }
    const bool subview =
        std::find(views.begin(), views.end(), shown) != views.end();
    if (subview)
      builder.setSuperview(*shown, &object);
    resources::Object *below = builder.compile(*shown);
    if (!below)
      continue;
    entry->setObject("NSView", below);
    entry->setObject("NSTabView", &object);
    list->append(entry);
    if (i == 0 || i == selected)
      below->setObject("NSNextKeyView", &object);
    if (subview) {
      // Such a storyboard has it only to a view that is swapped.
      if (!builder.isOldStoryboard() || shown->getName() != "view" ||
          document::findValue(*shown, "customClass"))
        object.setObject("NSNextKeyView", below);
      subviews->append(below);
      object.setObject("NSSelectedTabViewItem", entry);
    }
  }

  // Without a font the labels have the small system font.
  object.setObject("NSFont",
                   reader.child("font", "font")
                       ? readFont(reader, 0, builder)
                       : makeSystemFont(".AppleSystemUIFont", 11, 3100,
                                        builder));
  object.setInteger("NSTvFlags",
                    type | static_cast<int64_t>(size) << ControlSizeShift);
  if (reader.flag("allowsTruncatedLabels", true))
    object.setBoolean("NSAllowTruncatedLabels", true);
  if (reader.flag("drawsBackground", true))
    object.setBoolean("NSDrawsBackground", true);
}

} // namespace appkit
