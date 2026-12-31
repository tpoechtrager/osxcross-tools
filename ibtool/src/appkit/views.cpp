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

// NSView and what all views share, and the views of custom classes.

#include "appkit/views.h"

#include <algorithm>
#include <cstdio>
#include <vector>

#include "appkit/elements.h"
#include "appkit/flags.h"
#include "nib/custom-class.h"
#include "target/class-names.h"

namespace appkit {

namespace {

// NSvFlags.
const uint32_t FlexibleMinX = 1;
const uint32_t WidthSizable = 2;
const uint32_t FlexibleMaxX = 4;
const uint32_t FlexibleMinY = 8;
const uint32_t HeightSizable = 16;
const uint32_t FlexibleMaxY = 32;
const uint32_t AutoresizesSubviews = 0x100;
const uint32_t NoFocusRing = 0x1000;
const uint32_t Hidden = 0x80000000;

struct Mask {
  const char *attribute;
  uint32_t mask;
};

const Mask ResizingMasks[] = {
    {"flexibleMinX", FlexibleMinX}, {"widthSizable", WidthSizable},
    {"flexibleMaxX", FlexibleMaxX}, {"flexibleMinY", FlexibleMinY},
    {"heightSizable", HeightSizable}, {"flexibleMaxY", FlexibleMaxY}};

// The priorities of a missing attribute.
const int MissingHugging = 250;
const int MissingResistance = 750;

std::string formatNumber(double value) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.15g", value == 0 ? 0.0 : value);
  return text;
}

uint32_t readResizingMask(document::Reader &reader, nib::Builder &builder) {
  const document::Node *node =
      reader.child("autoresizingMask", "autoresizingMask");
  // Without the element, a view stays at the top left.
  if (!node)
    return FlexibleMaxX | FlexibleMinY;
  document::Reader mask(*node, builder.getPass().problems);
  uint32_t result = 0;
  for (const Mask &entry : ResizingMasks)
    if (mask.yes(entry.attribute))
      result |= entry.mask;
  return result;
}

// Whether the archive of an object of this class can have the key.
bool hasKey(const resources::Object &object, const char *key) {
  for (const resources::KeyRule &rule : object.getRule()->keys)
    if (rule.name == key)
      return true;
  return false;
}

// NSHuggingPriority or NSAntiCompressionPriority: only if it is not the one
// of the class.
void setPriority(document::Reader &reader, const char *horizontal,
                 const char *vertical, int missing, int usualHorizontal,
                 int usualVertical, const char *key,
                 resources::Object &object, nib::Builder &builder) {
  // What a missing attribute stands for need not be what the class has.
  const int64_t h = reader.integer(horizontal, missing);
  const int64_t v = reader.integer(vertical, missing);
  if (h < 1 || h > 1000)
    reader.refuse(horizontal);
  if (v < 1 || v > 1000)
    reader.refuse(vertical);
  if (h == usualHorizontal && v == usualVertical)
    return;
  if (!hasKey(object, key))
    reader.refuse(h != usualHorizontal ? horizontal : vertical);
  else
    object.setObject(key, builder.getGraph().text(
                              "NSString", "{" + std::to_string(h) + ", " +
                                              std::to_string(v) + "}"));
}

// The subviews in the order of the document, or in the other one.
void addSubviews(document::Reader &reader, resources::Object &object,
                 bool emptySubviews, bool reverse, nib::Builder &builder) {
  const document::Node *node = reader.child("subviews", "");
  std::vector<const document::Node *> children;
  if (node) {
    document::Reader subviews(*node, builder.getPass().problems);
    children = node->getChildren();
  }
  if (children.empty() && !emptySubviews)
    return;
  if (reverse)
    std::reverse(children.begin(), children.end());

  resources::Object *list = builder.getGraph().list("NSMutableArray");
  object.setObject("NSSubviews", list);
  for (const document::Node *child : children) {
    if (!isView(child->getName())) {
      builder.getPass().problems.add(
          *child, document::describe(*child) + " is not supported.");
      continue;
    }
    builder.setParent(*child, &object);
    if (resources::Object *view = builder.compile(*child))
      list->append(view);
  }
}

// The keys without the subviews.
void fillViewBase(document::Reader &reader, resources::Object &object,
                  const ViewClass &view, nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  Flags flags(view.flags);
  const uint32_t mask = readResizingMask(reader, builder);
  // A scroll view sizes its content view, which keeps no mask.
  if (node.getName() != "clipView")
    flags.set(mask);
  else if (mask != (WidthSizable | HeightSizable))
    reader.refuseElement("that does not resize with its scroll view is not "
                         "supported");
  flags.set(AutoresizesSubviews,
            reader.flag("autoresizesSubviews", true));
  flags.set(Hidden, reader.flag("hidden", false));
  if (!flags.empty())
    object.setInteger("NSvFlags", flags.value());

  const nib::Rect *frame = builder.getPass().frames.find(node);
  if (!frame) {
    reader.refuseElement("without a frame is not supported");
  } else if (frame->x == 0 && frame->y == 0) {
    object.setObject("NSFrameSize",
                     builder.getGraph().text(
                         "NSString",
                         formatSize(frame->width, frame->height)));
  } else {
    object.setObject("NSFrame", builder.getGraph().text("NSString",
                                                        formatRect(*frame)));
  }

  // The content view of a window has no superview.
  const document::Node *parent = node.getParent();
  resources::Object *superview = nullptr;
  if (parent && (parent->getName() == "subviews" ||
                 parent->getName() == "scrollView"))
    superview = builder.getParent(node);
  object.setObject("NSNextResponder", superview);
  if (superview)
    object.setObject("NSSuperview", superview);

  // Set by the editor for a frame that does not fit the constraints.
  reader.yes("misplaced");
  // These have no effect without constraints.
  reader.flag("fixedFrame", false);
  reader.flag("translatesAutoresizingMaskIntoConstraints", true);

  // A scroller has a layer with and without "wantsLayer".
  if (reader.flag("wantsLayer", false) || node.getName() == "scroller")
    object.setBoolean("NSViewIsLayerTreeHost", true);
  object.setObject("NSNibTouchBar", nullptr);
  object.setBoolean("NSViewWantsBestResolutionOpenGLSurface", true);
  setPriority(reader, "horizontalHuggingPriority", "verticalHuggingPriority",
              MissingHugging, view.horizontalHugging, view.verticalHugging,
              "NSHuggingPriority", object, builder);
  setPriority(reader, "horizontalCompressionResistancePriority",
              "verticalCompressionResistancePriority", MissingResistance,
              750, 750, "NSAntiCompressionPriority", object, builder);
  object.setObject("IBNSSafeAreaLayoutGuide", nullptr);
  object.setObject("IBNSLayoutMarginsGuide", nullptr);
  object.setInteger("IBNSClipsToBounds", 0);
}

// The bit of a view that has no focus ring. Controls do not have it.
uint32_t readFocusRing(document::Reader &reader) {
  const document::Choice types[] = {{"none", 1}, {nullptr, 0}};
  return reader.choice("focusRingType", types, 0) ? NoFocusRing : 0;
}

} // unnamed namespace

bool isView(const std::string &name) {
  for (const char *view :
       {"view", "customView", "button", "textField", "imageView",
        "popUpButton", "box", "scrollView", "clipView", "scroller",
        "textView"})
    if (name == view)
      return true;
  return false;
}

std::string formatSize(double width, double height) {
  return "{" + formatNumber(width) + ", " + formatNumber(height) + "}";
}

std::string formatRect(const nib::Rect &rect) {
  return "{" + formatSize(rect.x, rect.y) + ", " +
         formatSize(rect.width, rect.height) + "}";
}

void fillViewKeys(document::Reader &reader, resources::Object &object,
                  const ViewClass &view, nib::Builder &builder) {
  fillViewBase(reader, object, view, builder);
  addSubviews(reader, object, view.emptySubviews, /*reverse=*/false,
              builder);
}

void fillView(document::Reader &reader, resources::Object &object,
              nib::Builder &builder) {
  const ViewClass view = {readFocusRing(reader), 250, 250, false};
  fillViewKeys(reader, object, view, builder);
}

// In a "direct" document the NIB makes the view of a <customView> itself;
// otherwise it is an NSCustomView, which makes it when the NIB is loaded.
resources::Object *createCustomView(document::Reader &reader,
                                    const nib::Element &,
                                    nib::Builder &builder) {
  if (builder.getPass().head.direct)
    return nib::makeSwapper(reader, builder, nib::readClass(reader),
                            "NSView");
  return builder.getGraph().make("NSCustomView", "NSCustomView");
}

void fillCustomView(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder) {
  const ViewClass view = {readFocusRing(reader), 250, 250, false};
  if (builder.getPass().head.direct) {
    fillViewKeys(reader, object, view, builder);
    return;
  }
  const nib::ClassAttributes attributes = nib::readClass(reader);
  std::string name = "NSView";
  if (!attributes.name.empty()) {
    name = target::getCustomClass(attributes.name, attributes.module,
                                  attributes.targetProvider,
                                  builder.getPass().target)
               .name;
    object.setObject("IBClassReference",
                     nib::makeClassReference(builder, attributes));
  } else if (attributes.hasModule) {
    reader.refuseElement("with a module needs a custom class");
  }
  object.setObject("NSClassName",
                   builder.getGraph().text("NSString", name));
  fillViewBase(reader, object, view, builder);
  // Apple's ibtool has the subviews of an NSCustomView from the last to the
  // first.
  addSubviews(reader, object, view.emptySubviews, /*reverse=*/true, builder);
}

} // namespace appkit
