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
                                  resources::Object &subviews,
                                  nib::Builder &builder) {
  const document::Node *node = reader.child(element, key);
  if (!node) {
    reader.refuseElement("needs a content view and two scrollers");
    return nullptr;
  }
  builder.setSuperview(*node, &scrollView);
  builder.setParent(*node, &scrollView);
  resources::Object *view = builder.compile(*node);
  if (!view)
    return nullptr;
  subviews.append(view);
  return node;
}

void setScrollAmounts(document::Reader &reader, resources::Object &object) {
  // In the order of the archive.
  const char *const attributes[] = {"horizontalPageScroll",
                                    "verticalPageScroll",
                                    "horizontalLineScroll",
                                    "verticalLineScroll"};
  util::Bytes amounts;
  bool usual = true;
  for (const char *attribute : attributes) {
    const double amount = reader.number(attribute, UsualScrollAmount);
    if (amount < 0 || amount > LargestScrollAmount) {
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
  if (const document::Node *content = reader.child("clipView", "contentView"))
    placeContent(reader.getNode(), *content, border.width, builder);
  const document::Node *clipView =
      compilePart(reader, "clipView", "contentView", object, *subviews,
                  builder);
  const document::Node *horizontal =
      compilePart(reader, "scroller", "horizontalScroller", object,
                  *subviews, builder);
  const document::Node *vertical =
      compilePart(reader, "scroller", "verticalScroller", object, *subviews,
                  builder);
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
  flags.set(HorizontalScroller, reader.flag("hasHorizontalScroller", true));
  flags.set(VerticalScroller, reader.flag("hasVerticalScroller", true));
  flags.set(AutohidesScrollers, reader.flag("autohidesScrollers", false));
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
  setScrollAmounts(reader, object);
  object.setNumber("NSMinMagnification", 0.25);
  object.setNumber("NSMaxMagnification", 4);
  object.setNumber("NSMagnification", 1);
}

void fillClipView(document::Reader &reader, resources::Object &object,
                  nib::Builder &builder) {
  const ViewClass view = {0, 250, 250, false};
  const document::Node *subviews = reader.child("subviews", "");
  if (!subviews || subviews->getChildren().size() != 1 ||
      subviews->getChildren()[0]->getName() != "textView") {
    reader.refuseElement("with another content than one text view is not "
                         "supported");
    return;
  }
  const document::Node &text = *subviews->getChildren()[0];
  if (const nib::Rect *frame = builder.findFrame(reader.getNode()))
    builder.setFrame(text, nib::Rect{0, 0, frame->width, frame->height});
  fillViewKeys(reader, object, view, builder);
  resources::Graph &graph = builder.getGraph();

  resources::Object *document = builder.findObject(text);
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
  // The pointer over a text view.
  resources::Object *cursor = graph.make("NSCursor", "NSCursor");
  cursor->setObject("NSHotSpot", graph.text("NSString", "{1, -1}"));
  cursor->setInteger("NSCursorType", 0);
  object.setObject("NSCursor", cursor);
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
