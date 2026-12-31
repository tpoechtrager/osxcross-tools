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

// NSTextView with its text system.

#include "appkit/elements.h"

#include <algorithm>
#include <string>

#include "appkit/colors.h"
#include "appkit/flags.h"
#include "appkit/views.h"

namespace appkit {

namespace {

// NSFlags of NSTextViewSharedData.
const uint32_t SharedAlways = 0x905;
const uint32_t Editable = 0x2;
const uint32_t ImportsGraphics = 0x8;
const uint32_t UsesFindPanel = 0x2000;
// NSTVFlags of a text view that is vertically resizable.
const uint32_t TextViewFlags = 0x86;
// NSLMFlags.
const uint32_t LayoutAlways = 0x66;
const uint32_t NonContiguousLayout = 0x80;

resources::Object *makeString(resources::Graph &graph,
                              const std::string &text) {
  return graph.text("NSString", text);
}

// The system color that the <color> of this key names.
resources::Object *readNeededColor(document::Reader &reader, const char *key,
                             nib::Builder &builder) {
  const std::string name = readColorName(reader, key, builder);
  if (name.empty()) {
    reader.refuseElement(std::string("without its ") + key +
                         " is not supported");
    return nullptr;
  }
  return makeSystemColor(reader, name, builder);
}

// The <size> of this key. False without it.
bool readSize(document::Reader &reader, const char *key, double &width,
              double &height, nib::Builder &builder) {
  const document::Node *node = reader.child("size", key);
  if (!node)
    return false;
  document::Reader size(*node, builder.getPass().problems);
  width = size.number("width", 0);
  height = size.number("height", 0);
  return true;
}

resources::Object *makeContainer(resources::Object &textView, double width,
                                 bool nonContiguous,
                                 nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *container =
      graph.make("NSTextContainer", "NSTextContainer");
  resources::Object *manager =
      graph.make("NSLayoutManager", "NSLayoutManager");
  resources::Object *storage = graph.make("NSTextStorage", "NSTextStorage");
  storage->setObject("NSString", graph.text("NSMutableString", ""));
  storage->setObject("NSDelegate", nullptr);
  resources::Object *containers = graph.list("NSMutableArray");
  containers->append(container);
  manager->setObject("NSTextStorage", storage);
  manager->setObject("NSTextContainers", containers);
  manager->setInteger("NSLMFlags",
                      LayoutAlways |
                          (nonContiguous ? NonContiguousLayout : 0));
  manager->setObject("NSDelegate", nullptr);
  container->setObject("NSLayoutManager", manager);
  container->setObject("NSTextLayoutManager", nullptr);
  container->setObject("NSTextView", &textView);
  container->setNumber("NSWidth", width);
  container->setNumber("NSMinWidth", 15);
  container->setInteger("NSTCFlags", 1);
  return container;
}

// The attributes of selected text and of links, which no document sets.
resources::Object *makeSelectedAttributes(document::Reader &reader,
                                          nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *attributes = graph.dictionary("NSDictionary");
  attributes->append(
      makeString(graph, "NSBackgroundColor"),
      makeSystemColor(reader, "selectedTextBackgroundColor", builder));
  attributes->append(
      makeString(graph, "NSColor"),
      makeSystemColor(reader, "selectedTextColor", builder));
  return attributes;
}

resources::Object *makeLinkAttributes(document::Reader &reader,
                                      nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *cursor = graph.make("NSCursor", "NSCursor");
  cursor->setObject("NSHotSpot", makeString(graph, "{8, -8}"));
  cursor->setInteger("NSCursorType", 13);
  resources::Object *attributes = graph.dictionary("NSDictionary");
  attributes->append(makeString(graph, "NSColor"),
                     makeSystemColor(reader, "linkColor", builder));
  attributes->append(makeString(graph, "NSCursor"), cursor);
  attributes->append(makeString(graph, "NSUnderline"), graph.integer(1));
  return attributes;
}

resources::Object *makeSharedData(document::Reader &reader,
                                  nib::Builder &builder) {
  resources::Object *data = builder.getGraph().make("NSTextViewSharedData",
                                                    "NSTextViewSharedData");
  Flags flags(SharedAlways);
  flags.set(Editable, reader.flag("editable", true));
  flags.set(ImportsGraphics, reader.flag("importsGraphics", true));
  const document::Choice styles[] = {
      {"panel", 1}, {"bar", 2}, {nullptr, 0}};
  const int64_t find = reader.choice("findStyle", styles, 0);
  flags.set(UsesFindPanel, find == 1);
  data->setBoolean("NSAutomaticTextCompletionDisabled", false);
  data->setInteger("NSFlags", flags.value());
  data->setInteger("NSMoreFlags", 1);
  data->setInteger("NSTextCheckingTypes", 0);
  data->setObject("NSMarkedAttributes", nullptr);
  data->setObject("NSBackgroundColor",
                  readNeededColor(reader, "backgroundColor", builder));
  data->setObject("NSSelectedAttributes",
                  makeSelectedAttributes(reader, builder));
  data->setObject("NSInsertionColor",
                  readNeededColor(reader, "insertionPointColor", builder));
  data->setObject("NSLinkAttributes", makeLinkAttributes(reader, builder));
  data->setObject("NSDefaultParagraphStyle", nullptr);
  data->setObject("NSTextFinder", nullptr);
  data->setInteger("NSPreferredTextFinderStyle", find);
  data->setObject("NSTextHighlightAttributes", nullptr);
  data->setInteger("NSWritingToolsFlags", 256);
  return data;
}

// Whether the mask of the view has this bit.
bool hasMask(document::Reader &reader, const char *attribute,
             nib::Builder &builder) {
  const document::Node *node =
      reader.child("autoresizingMask", "autoresizingMask");
  return node && document::Reader(*node, builder.getPass().problems)
                     .yes(attribute);
}

// The minimum size is not in the output. Apple's ibtool raises the maximum to
// the sizes that the views have before it places them, those of the document,
// and to that of the scroll view. A text view that follows the width of its
// clip view grows with it on the way. The maximum is left out if the text view
// has that size in the end.
void setMaximumSize(document::Reader &reader, resources::Object &object,
                    bool horizontally, nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  const document::Node &clipView = *node.getParent()->getParent();
  const nib::Frames &frames = builder.getPass().frames;
  const nib::Rect *frame = builder.findFrame(node);
  const nib::Rect *text = frames.find(node);
  const nib::Rect *clip = frames.find(clipView);
  const nib::Rect *scroll = builder.findFrame(*clipView.getParent());
  double width = 0, height = 0;
  readSize(reader, "minSize", width, height, builder);
  if (!readSize(reader, "maxSize", width, height, builder) || !text ||
      !clip || !scroll || width < 0 || height < 0) {
    reader.refuseElement("needs a maximum size");
    return;
  }
  double least = std::max({text->width, clip->width, scroll->width});
  const double tallest = std::max(clip->height, scroll->height);
  if (!horizontally && hasMask(reader, "widthSizable", builder))
    least = std::max(least, text->width + scroll->width - clip->width);
  // Without Auto Layout, only a maximum that nothing raises is measured.
  if (!builder.getPass().head.autolayout && (width < least || height < tallest))
    reader.refuseElement("with a maximum size below that of its views needs "
                         "Auto Layout");
  width = std::max(width, least);
  height = std::max(height, tallest);
  if (width != frame->width || height != frame->height)
    object.setObject("NSMaxSize", makeString(builder.getGraph(),
                                             formatSize(width, height)));
}

} // unnamed namespace

void fillTextView(document::Reader &reader, resources::Object &object,
                  nib::Builder &builder) {
  const ViewClass view = {0, 250, 250, false};
  fillViewKeys(reader, object, view, builder);

  // The clip view has given its text view its size.
  const nib::Rect *frame = builder.findFrame(reader.getNode());
  const document::Node *list = reader.getNode().getParent();
  if (!frame || !list || !list->getParent() ||
      list->getParent()->getName() != "clipView") {
    reader.refuseElement("outside of a scroll view is not supported");
    return;
  }

  const bool nonContiguous =
      reader.flag("allowsNonContiguousLayout", false);
  object.setObject("NSTextContainer",
                   makeContainer(object, frame->width, nonContiguous,
                                 builder));
  object.setObject("NSSharedData", makeSharedData(reader, builder));
  // What a missing attribute stands for depends on the version of the tool,
  // so only a text view with it is supported.
  if (!reader.yes("verticallyResizable"))
    reader.refuseElement("that is not vertically resizable is not supported");
  object.setInteger("NSTVFlags", TextViewFlags);

  setMaximumSize(reader, object, /*horizontally=*/false, builder);
  object.setObject("NSDelegate", nullptr);
  object.setObject("NSTextViewTextColor",
                   readNeededColor(reader, "textColor", builder));
}

} // namespace appkit
