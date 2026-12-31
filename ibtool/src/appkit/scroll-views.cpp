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

// NSScrollView, NSClipView and NSScroller.

#include "appkit/elements.h"

#include <cstring>
#include <string>
#include <vector>

#include "appkit/colors.h"
#include "appkit/flags.h"
#include "appkit/tables.h"
#include "appkit/views.h"
#include "common/base/util/bytes.h"

namespace appkit {

namespace {

// NSsFlags of a scroll view.
const uint32_t VerticalScroller = 0x10;
const uint32_t HorizontalScroller = 0x20;
const uint32_t AutohidesScrollers = 0x200;
const uint32_t NoVerticalElasticity = 0x1000;
const uint32_t VerticalElasticity = 0x2000;
const uint32_t NoHorizontalElasticity = 0x4000;
const uint32_t HorizontalElasticity = 0x8000;
const uint32_t PredominantAxis = 0x10000;
const uint32_t ScrollViewAlways = 0x20800;

// NSsFlags of a scroller.
const uint32_t Horizontal = 0x1;
const uint32_t SmallScroller = 0x100;
const uint32_t MiniScroller = 0x200;

// NScvFlags.
const uint32_t CopiesNoContent = 2;
const uint32_t DrawsBackground = 4;

// Each border: the bits of NSsFlags and the width on each side.
struct Border {
  uint32_t flags;
  double width;
};

const Border Borders[] = {{0, 0}, {1, 1}, {2, 1}, {3, 2}};

// NSScrollAmts has four floats and is left out if all are the usual one.
// Apple's ibtool writes 0 for a negative amount; it is refused, as are amounts
// that no scroll view needs.
const double UsualScrollAmount = 10;
const double LargestScrollAmount = 100000;

// The width of a scroller that is shown, regular and small.
const double ScrollerWidth = 17;
const double SmallScrollerWidth = 15;

// A smaller content view changes its text view: the view does not get less
// high than one line.
const double LeastWidth = 20;
const double LeastHeight = 17;

const Border &readBorder(document::Reader &reader) {
  const document::Choice borders[] = {
      {"none", 0}, {"line", 1}, {"bezel", 2}, {"groove", 3}, {nullptr, 0}};
  return Borders[reader.choice("borderType", borders, 2)];
}

// The <clipView> or <scroller> of a scroll view, compiled. Null with a
// problem without it.
const document::Node *compilePart(document::Reader &reader,
                                  const char *element, const char *key,
                                  resources::Object &scrollView,
                                  nib::Builder &builder) {
  const document::Node *node = reader.child(element, key);
  if (!node) {
    reader.refuseElement("needs a content view and two scrollers");
    return nullptr;
  }
  builder.setSuperview(*node, &scrollView);
  builder.setParent(*node, &scrollView);
  return builder.compile(*node) ? node : nullptr;
}

// Apple's ibtool hides the scrollers of a table scroll view or shows them,
// whatever they say: with "autohidesScrollers" none is needed, as a table
// without rows is not too high and one that is too wide is refused. A shown
// one gets its place, a hidden one keeps the frame of the document. 'inner' is
// the frame of the content view and 'header' the height of the table header.
void placeScroller(document::Reader &reader, const char *key, bool present,
                   bool shown, const nib::Rect &inner, double header,
                   nib::Builder &builder) {
  const document::Node *node = reader.child("scroller", key);
  if (!node)
    return; // compilePart() refuses it
  const std::string *given = document::findValue(*node, "controlSize");
  const std::string size = given ? *given : "regular";
  const std::string *value = document::findValue(*node, "hidden");
  const bool hidden = value && *value == "YES";
  document::Reader scroller(*node, builder.getPass().problems);
  // What one that the scroll view does not have gets was not measured.
  if (!present) {
    if (!hidden)
      scroller.refuseElement("that its scroll view does not have needs to be "
                             "hidden");
    return;
  }
  builder.setNote(*node, std::unique_ptr<nib::Note>(new ScrollerNote(!shown)));
  if (!shown)
    return;
  if (size != "regular" && size != "small")
    scroller.refuseElement("of this size that is shown is not supported");
  const double width = size == "small" ? SmallScrollerWidth : ScrollerWidth;
  const bool horizontal = std::string(key) == "horizontalScroller";
  builder.setFrame(
      *node, horizontal
                 ? nib::Rect{inner.x, inner.y + inner.height - width,
                             inner.width, width}
                 : nib::Rect{inner.x + inner.width - width, inner.y + header,
                             width, inner.height - header});
}

// 'line' is the height of a row and its spacing in a table scroll view, which
// has that for both line amounts, and null for other views.
void setScrollAmounts(document::Reader &reader, const double *line,
                      resources::Object &object) {
  // In the order of the archive.
  const char *const attributes[] = {"horizontalPageScroll",
                                    "verticalPageScroll",
                                    "horizontalLineScroll",
                                    "verticalLineScroll"};
  util::Bytes amounts;
  bool usual = true;
  for (const char *attribute : attributes) {
    double amount = reader.number(attribute, UsualScrollAmount);
    // A table replaces the line amounts of the document, which have to be in
    // the range like the others.
    bool inside = amount >= 0 && amount <= LargestScrollAmount;
    if (line && std::strstr(attribute, "Line"))
      amount = *line;
    inside = inside && amount >= 0 && amount <= LargestScrollAmount;
    if (!inside) {
      reader.refuse(attribute);
      return;
    }
    usual = usual && amount == UsualScrollAmount;
    const float value = static_cast<float>(amount);
    uint32_t bits;
    static_assert(sizeof(bits) == sizeof(value), "float is not 32 bits");
    std::memcpy(&bits, &value, sizeof(bits));
    util::appendBE32(amounts, bits);
  }
  if (!usual)
    object.setData("NSScrollAmts", amounts);
}

void fillScrollerKeys(document::Reader &reader, resources::Object &object,
                      nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *scrollView = builder.getParent(reader.getNode());
  resources::Object *action = graph.text("NSString", "_doScroller:");
  object.setBoolean("NSAllowsLogicalLayoutDirection",
                    builder.getPass().target.localized);
  object.setObject("NSControlAction", action);
  object.setObject("NSControlTarget", scrollView);
  object.setObject("NSAction", action);
  object.setObject("NSTarget", scrollView);
  object.setInteger("NSControlSize", 0);
  object.setBoolean("NSControlContinuous", false);
  object.setBoolean("NSControlRefusesFirstResponder", false);
  object.setBoolean("NSControlUsesSingleLineMode", false);
  object.setInteger("NSControlTextAlignment", 0);
  object.setInteger("NSControlLineBreakMode", 0);
  object.setInteger("NSControlWritingDirection", 0);
  object.setInteger("NSControlSendActionMask", 4);
}

// Whether constraints tie both sides of one direction of the view to views
// beside it, and none gives it that size.
bool isSizedBySiblings(const document::Node &view) {
  const document::Node *superview =
      view.getParent() ? view.getParent()->getParent() : nullptr;
  if (!superview)
    return false;
  const char *const sides[2][3] = {{"leading", "trailing", "width"},
                                   {"top", "bottom", "height"}};
  bool tied[2][3] = {};
  for (const document::Node *owner : {&view, superview}) {
    const document::Node *list =
        document::findChild(*owner, "constraints", "");
    if (!list)
      continue;
    for (const document::Node *constraint : list->getChildren()) {
      const std::string *items[2] = {
          document::findValue(*constraint, "firstItem"),
          document::findValue(*constraint, "secondItem")};
      const std::string *attributes[2] = {
          document::findValue(*constraint, "firstAttribute"),
          document::findValue(*constraint, "secondAttribute")};
      for (int i = 0; i < 2; ++i) {
        const std::string &item =
            items[i] ? *items[i] : (i ? std::string() : owner->getID());
        if (item != view.getID() || !attributes[i])
          continue;
        const std::string *other = items[1 - i];
        const bool sibling = other && *other != superview->getID();
        for (int axis = 0; axis < 2; ++axis) {
          for (int side = 0; side < 2; ++side)
            if (sibling && *attributes[i] == sides[axis][side])
              tied[axis][side] = true;
          if (!items[1] && *attributes[i] == sides[axis][2])
            tied[axis][2] = true;
        }
      }
    }
  }
  return (tied[0][0] && tied[0][1] && !tied[0][2]) ||
         (tied[1][0] && tied[1][1] && !tied[1][2]);
}

} // unnamed namespace

// Apple's ibtool places the content view inside of the border and gives the
// text view its size, whatever the document says of the two.
void placeContent(const document::Node &scrollView,
                  const document::Node &clipView, double border,
                  nib::Builder &builder) {
  const nib::Rect *outer = builder.findFrame(scrollView);
  if (!outer)
    return; // fillViewKeys() refuses it
  const nib::Rect inner = {border, border, outer->width - 2 * border,
                           outer->height - 2 * border};
  if (!(inner.width >= LeastWidth && inner.height >= LeastHeight))
    document::Reader(scrollView, builder.getPass().problems)
        .refuseElement("that is this small is not supported");
  builder.setFrame(clipView, inner);
}

void fillScrollView(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder) {
  const ViewClass view = {readFocusRing(reader), 250, 250, false};
  fillViewKeys(reader, object, view, builder);
  resources::Graph &graph = builder.getGraph();
  resources::Object *subviews = graph.list("NSMutableArray");
  object.setObject("NSSubviews", subviews);

  const Border &border = readBorder(reader);
  // From macOS 15.0 on, Apple's ibtool then writes a minimum size of the text
  // view, which depends on sizes in ways that are not known.
  if (!border.width && !builder.getPass().head.autolayout &&
      builder.getPass().target.deployment >= target::Version(15, 0))
    reader.refuseElement("without a border needs Auto Layout from macOS 15.0 "
                         "on");
  const document::Node *content = reader.child("clipView", "contentView");
  if (content)
    placeContent(reader.getNode(), *content, border.width, builder);
  const document::Node *table = content ? findTable(*content) : nullptr;
  // Below macOS 15.0, Apple's ibtool computes such a size itself, from those
  // of the other views, and gives the table and the scrollers theirs by it.
  if (table && builder.getPass().target.deployment < target::Version(15, 0) &&
      !document::findValue(reader.getNode(), "misplaced") &&
      isSizedBySiblings(reader.getNode()))
    reader.refuseElement("with a table and a size that the views beside it "
                         "give is not supported below macOS 15.0");
  const document::Node *header = reader.child("tableHeaderView", "headerView");
  if (header && !table)
    reader.refuseElement("with a table header and no table is not supported");
  if (header && table) {
    const std::string *used = document::findValue(*table, "headerView");
    if (!used || *used != header->getID())
      document::Reader(*header, builder.getPass().problems)
          .refuseElement("that its table does not refer to is not supported");
  }
  const bool horizontalBar = reader.flag("hasHorizontalScroller", true);
  const bool verticalBar = reader.flag("hasVerticalScroller", true);
  const bool autohides = reader.flag("autohidesScrollers", false);
  resources::Object *headerClip = nullptr;
  const nib::Rect *inner = content ? builder.findFrame(*content) : nullptr;
  if (table && inner) {
    placeTable(*table, header, *inner, builder);
    const nib::Rect *top = header ? builder.findFrame(*header) : nullptr;
    const double headerHeight = top ? top->height : 0;
    if (header)
      headerClip = makeHeaderClip(
          nib::Rect{inner->x, inner->y, inner->width, headerHeight}, object,
          builder);
    placeScroller(reader, "horizontalScroller", horizontalBar,
                  horizontalBar && !autohides, *inner, headerHeight, builder);
    placeScroller(reader, "verticalScroller", verticalBar,
                  verticalBar && !autohides, *inner, headerHeight, builder);
  }
  const document::Node *clipView =
      compilePart(reader, "clipView", "contentView", object, builder);
  const document::Node *horizontal =
      compilePart(reader, "scroller", "horizontalScroller", object, builder);
  const document::Node *vertical =
      compilePart(reader, "scroller", "verticalScroller", object, builder);
  resources::Object *headerView = nullptr;
  if (headerClip) {
    builder.setSuperview(*header, headerClip);
    builder.setParent(*header, &object);
    headerView = builder.compile(*header);
  }
  for (const document::Node *part : getSubviews(reader.getNode())) {
    resources::Object *view = builder.findObject(*part);
    if (!view)
      continue;
    subviews->append(view);
    // The clip view of the header follows that of the content.
    if (headerView && part == content) {
      subviews->append(headerClip);
      resources::Object *list = graph.list("NSMutableArray");
      list->append(headerView);
      headerClip->setObject("NSSubviews", list);
      headerClip->setObject("NSNextKeyView", headerView);
      headerClip->setObject("NSDocView", headerView);
      if (resources::Object *rows = builder.findObject(*table))
        headerView->setObject("NSTableView", rows);
      object.setObject("NSHeaderClipView", headerClip);
    }
  }
  if (!clipView || !horizontal || !vertical)
    return;
  if (clipView->getIndex() > horizontal->getIndex() ||
      horizontal->getIndex() > vertical->getIndex())
    reader.refuseElement("with its parts in another order is not supported");
  object.setObject("NSNextKeyView", builder.findObject(*clipView));
  object.setObject("NSContentView", builder.findObject(*clipView));
  object.setObject("NSHScroller", builder.findObject(*horizontal));
  object.setObject("NSVScroller", builder.findObject(*vertical));

  Flags flags(ScrollViewAlways | border.flags);
  flags.set(HorizontalScroller, horizontalBar);
  flags.set(VerticalScroller, verticalBar);
  flags.set(AutohidesScrollers, autohides);
  const document::Choice elasticity[] = {
      {"automatic", 0}, {"none", 1}, {"allowed", 2}, {nullptr, 0}};
  const int64_t horizontally =
      reader.choice("horizontalScrollElasticity", elasticity, 0);
  flags.set(NoHorizontalElasticity, horizontally == 1);
  flags.set(HorizontalElasticity, horizontally == 2);
  const int64_t vertically =
      reader.choice("verticalScrollElasticity", elasticity, 0);
  flags.set(NoVerticalElasticity, vertically == 1);
  flags.set(VerticalElasticity, vertically == 2);
  flags.set(PredominantAxis,
            reader.flag("usesPredominantAxisScrolling", true));
  object.setInteger("NSsFlags", flags.value());
  double line = 0;
  if (table)
    if (const auto *note =
            static_cast<const RowNote *>(builder.findNote(*table)))
      line = note->line;
  setScrollAmounts(reader, table ? &line : nullptr, object);
  object.setNumber("NSMinMagnification", 0.25);
  object.setNumber("NSMaxMagnification", 4);
  object.setNumber("NSMagnification", 1);
}

void fillClipView(document::Reader &reader, resources::Object &object,
                  nib::Builder &builder) {
  const ViewClass view = {0, 250, 250, false};
  const document::Node *subviews = reader.child("subviews", "");
  const document::Node *table = findTable(reader.getNode());
  if (!table && (!subviews || subviews->getChildren().size() != 1 ||
                 subviews->getChildren()[0]->getName() != "textView")) {
    reader.refuseElement("with another content than one text view or table "
                         "is not supported");
    return;
  }
  const document::Node &content = *subviews->getChildren()[0];
  const nib::Rect *frame = builder.findFrame(reader.getNode());
  // The scroll view has placed a table.
  if (frame && !table)
    builder.setFrame(content, nib::Rect{0, 0, frame->width, frame->height});
  fillViewKeys(reader, object, view, builder);
  resources::Graph &graph = builder.getGraph();

  resources::Object *document = builder.findObject(content);
  object.setObject("NSNextKeyView", document);
  object.setObject("NSDocView", document);
  // <nil key="backgroundColor"/> says that there is none.
  if (const document::Node *none = reader.child("nil", "backgroundColor")) {
    document::Reader(*none, builder.getPass().problems);
  } else {
    resources::Object *color = readColor(reader, "backgroundColor", builder);
    object.setObject("NSBGColor",
                     color ? color
                           : makeSystemColor(reader, "controlBackgroundColor",
                                             builder));
  }
  if (table) {
    // Below a header, the content starts under it.
    const nib::Rect *below = builder.findFrame(*table);
    if (frame && below && below->height < frame->height)
      object.setObject(
          "NSBounds",
          graph.text("NSString",
                     formatRect(nib::Rect{0, below->height - frame->height,
                                          frame->width, frame->height})));
  } else {
    // The pointer over a text view.
    resources::Object *cursor = graph.make("NSCursor", "NSCursor");
    cursor->setObject("NSHotSpot", graph.text("NSString", "{1, -1}"));
    cursor->setInteger("NSCursorType", 0);
    object.setObject("NSCursor", cursor);
  }
  object.setBoolean("NSAutomaticallyAdjustsContentInsets", true);
  Flags flags(0);
  flags.set(DrawsBackground, reader.flag("drawsBackground", true));
  flags.set(CopiesNoContent, !reader.flag("copiesOnScroll", true));
  if (!flags.empty())
    object.setInteger("NScvFlags", flags.value());
}

void fillScroller(document::Reader &reader, resources::Object &object,
                  nib::Builder &builder) {
  const ViewClass view = {0, 250, 750, false};
  fillViewKeys(reader, object, view, builder);
  fillScrollerKeys(reader, object, builder);

  const document::Node &node = reader.getNode();
  const bool horizontal = reader.flag("horizontal", false);
  if (horizontal != (node.getKey() == "horizontalScroller"))
    reader.refuse("horizontal");
  const document::Choice sizes[] = {
      {"regular", 0}, {"small", SmallScroller}, {"mini", MiniScroller},
      {nullptr, 0}};
  Flags flags(static_cast<uint32_t>(reader.choice("controlSize", sizes, 0)));
  flags.set(Horizontal, horizontal);
  if (!flags.empty())
    object.setInteger("NSsFlags", flags.value());
  if (reader.has("doubleValue")) {
    const double value = reader.number("doubleValue", 0);
    if (value <= 0 || value > 1)
      reader.refuse("doubleValue");
    object.setNumber("NSCurValue", value);
  }
}

} // namespace appkit
