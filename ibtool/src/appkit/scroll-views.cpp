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

#include <string>
#include <vector>

#include "appkit/colors.h"
#include "appkit/flags.h"
#include "appkit/views.h"

namespace appkit {

namespace {

// NSsFlags.
const uint32_t BezelBorder = 0x2;
const uint32_t VerticalScroller = 0x10;
const uint32_t HorizontalScroller = 0x20;
const uint32_t ScrollViewAlways = 0x20800;
const uint32_t PredominantAxis = 0x10000;

// The width of the bezel border on each side.
const double Border = 1;

// NScvFlags.
const uint32_t DrawsBackground = 4;

// Scroll amounts other than these go into NSScrollAmts.
const double UsualScrollAmount = 10;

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
  builder.setParent(*node, &scrollView);
  resources::Object *view = builder.compile(*node);
  if (!view)
    return nullptr;
  subviews.append(view);
  return node;
}

// Apple's ibtool places the content view itself, so only a frame that is
// already there is supported.
void checkClipFrame(document::Reader &reader, const document::Node &clipView,
                    nib::Builder &builder) {
  const nib::Frames &frames = builder.getPass().frames;
  const nib::Rect *outer = frames.find(reader.getNode());
  const nib::Rect *inner = frames.find(clipView);
  if (outer && inner &&
      (inner->x != Border || inner->y != Border ||
       inner->width != outer->width - 2 * Border ||
       inner->height != outer->height - 2 * Border))
    reader.refuseElement("with a content view that does not fill it is not "
                         "supported");
}

void checkScrollAmount(document::Reader &reader, const char *attribute) {
  if (reader.number(attribute, UsualScrollAmount) != UsualScrollAmount)
    reader.refuse(attribute);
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

void fillScrollView(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder) {
  if (reader.child("subviews", "")) {
    reader.refuseElement("with subviews is not supported");
    return;
  }
  const ViewClass view = {0, 250, 250, false};
  fillViewKeys(reader, object, view, builder);
  resources::Graph &graph = builder.getGraph();
  resources::Object *subviews = graph.list("NSMutableArray");
  object.setObject("NSSubviews", subviews);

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
  checkClipFrame(reader, *clipView, builder);
  object.setObject("NSNextKeyView", builder.findObject(*clipView));
  object.setObject("NSContentView", builder.findObject(*clipView));
  object.setObject("NSHScroller", builder.findObject(*horizontal));
  object.setObject("NSVScroller", builder.findObject(*vertical));

  Flags flags(ScrollViewAlways | BezelBorder);
  flags.set(HorizontalScroller, reader.flag("hasHorizontalScroller", true));
  flags.set(VerticalScroller, reader.flag("hasVerticalScroller", true));
  flags.set(PredominantAxis,
            reader.flag("usesPredominantAxisScrolling", true));
  object.setInteger("NSsFlags", flags.value());
  for (const char *attribute :
       {"horizontalLineScroll", "horizontalPageScroll", "verticalLineScroll",
        "verticalPageScroll"})
    checkScrollAmount(reader, attribute);
  object.setNumber("NSMinMagnification", 0.25);
  object.setNumber("NSMaxMagnification", 4);
  object.setNumber("NSMagnification", 1);
}

void fillClipView(document::Reader &reader, resources::Object &object,
                  nib::Builder &builder) {
  const ViewClass view = {0, 250, 250, false};
  fillViewKeys(reader, object, view, builder);
  resources::Graph &graph = builder.getGraph();

  const document::Node *subviews = reader.child("subviews", "");
  if (!subviews || subviews->getChildren().size() != 1 ||
      subviews->getChildren()[0]->getName() != "textView") {
    reader.refuseElement("with another content than one text view is not "
                         "supported");
    return;
  }
  resources::Object *document =
      builder.findObject(*subviews->getChildren()[0]);
  object.setObject("NSNextKeyView", document);
  object.setObject("NSDocView", document);
  object.setObject("NSBGColor",
                   makeSystemColor(reader, "controlBackgroundColor", builder));
  // The pointer over a text view.
  resources::Object *cursor = graph.make("NSCursor", "NSCursor");
  cursor->setObject("NSHotSpot", graph.text("NSString", "{1, -1}"));
  cursor->setInteger("NSCursorType", 0);
  object.setObject("NSCursor", cursor);
  object.setBoolean("NSAutomaticallyAdjustsContentInsets", true);
  if (reader.flag("drawsBackground", true))
    object.setInteger("NScvFlags", DrawsBackground);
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
  if (horizontal)
    object.setInteger("NSsFlags", 1);
  if (reader.has("doubleValue")) {
    const double value = reader.number("doubleValue", 0);
    if (value <= 0 || value > 1)
      reader.refuse("doubleValue");
    object.setNumber("NSCurValue", value);
  }
}

} // namespace appkit
