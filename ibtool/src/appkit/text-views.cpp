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

#include "appkit/attributed-text.h"
#include "appkit/colors.h"
#include "appkit/flags.h"
#include "appkit/views.h"

namespace appkit {

namespace {

// NSFlags of NSTextViewSharedData.
const uint32_t SharedAlways = 0x800;
const uint32_t Selectable = 0x1;
const uint32_t Editable = 0x2;
const uint32_t RichText = 0x4;
const uint32_t ImportsGraphics = 0x8;
const uint32_t DrawsBackground = 0x100;
const uint32_t UsesFindPanel = 0x2000;

// The bits of NSFlags that one attribute gives, all off without it.
const struct {
  const char *attribute;
  uint32_t mask;
} Options[] = {{"usesFontPanel", 0x20},
               {"usesRuler", 0x40},
               {"continuousSpellChecking", 0x80},
               {"smartInsertDelete", 0x200},
               {"allowsUndo", 0x400},
               {"allowsDocumentBackgroundColorChange", 0x4000},
               {"grammarChecking", 0x8000},
               {"allowsImageEditing", 0x10000},
               {"quoteSubstitution", 0x20000},
               {"linkDetection", 0x40000},
               {"dataDetection", 0xc00000},
               {"dashSubstitution", 0x1000000},
               {"textReplacement", 0x2000000},
               {"spellingCorrection", 0x4000000},
               {"incrementalSearchingEnabled", 0x40000000},
               {"usesInspectorBar", 0x80000000}};

// NSTVFlags of a text view.
const uint32_t TextViewAlways = 0x84;
const uint32_t HorizontallyResizable = 0x1;
const uint32_t VerticallyResizable = 0x2;

// NSLMFlags.
const uint32_t LayoutAlways = 0x66;
const uint32_t NonContiguousLayout = 0x80;

// Without "verticallyResizable", a text view of a document of these versions
// of Xcode resizes, one of the earlier and later ones does not. Where the two
// borders are is only known to these versions.
const int64_t LastFixedVersion = 11134;
const int64_t FirstResizingVersion = 11191;
const int64_t LastResizingVersion = 13000;
const int64_t FirstLaterFixedVersion = 13122;

// In a document up to the first of these versions of Xcode, a text view without
// a text color gets textColor, a plain white background is textBackgroundColor
// and a plain black insertion point is as if none was given. From the second
// on, all stay as the document says.
const int64_t LastSystemColorVersion = 14200;
const int64_t FirstDocumentColorVersion = 14269;

resources::Object *makeString(resources::Graph &graph,
                              const std::string &text) {
  return graph.text("NSString", text);
}

// The blue of a text view that says no color for the pointer of its text.
resources::Object *makeInsertionColor(document::Reader &reader,
                                      nib::Builder &builder) {
  resources::Object *&object = builder.getNamed("color:insertion-point");
  if (object)
    return object;
  resources::Object *blue =
      makeSystemColor(reader, "systemBlueColor", builder);
  resources::Graph &graph = builder.getGraph();
  object = graph.make("NSColor", "NSColor");
  object->setInteger("NSColorSpace", 6);
  object->setObject("NSCatalogName", graph.text("NSString", "System"));
  object->setObject("NSColorName",
                    graph.text("NSString", "textInsertionPointColor"));
  object->setObject("NSColor", blue);
  return object;
}

bool readVerticallyResizable(document::Reader &reader, nib::Builder &builder) {
  if (reader.has("verticallyResizable"))
    return reader.flag("verticallyResizable", false);
  const document::Head &head = builder.getPass().head;
  if (head.hasToolsVersion &&
      (!head.isNewerThan(LastFixedVersion) ||
       head.toolsVersion >= FirstLaterFixedVersion))
    return false;
  if (head.hasToolsVersion && head.toolsVersion >= FirstResizingVersion &&
      !head.isNewerThan(LastResizingVersion))
    return true;
  reader.refuseElement("without verticallyResizable of this version of Xcode "
                       "is not supported");
  return false;
}

// The <size> of this key. False without it. A negative or incomplete one is
// refused.
bool readSize(document::Reader &reader, const char *key, double &width,
              double &height, nib::Builder &builder) {
  const document::Node *node = reader.child("size", key);
  if (!node)
    return false;
  document::Reader size(*node, builder.getPass().problems);
  if (!readDimensions(size, width, height) || width < 0 || height < 0)
    size.refuseElement("with this size is not supported");
  return true;
}

resources::Object *makeContainer(document::Reader &reader,
                                 resources::Object &textView,
                                 StoredText &stored, double width,
                                 bool nonContiguous,
                                 nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *container =
      graph.make("NSTextContainer", "NSTextContainer");
  resources::Object *manager =
      graph.make("NSLayoutManager", "NSLayoutManager");
  resources::Object *storage = graph.make("NSTextStorage", "NSTextStorage");
  stored = fillTextStorage(reader, *storage, builder);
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

// Whether the colors of the document are replaced by system colors, and refuses
// the element for a version of Xcode in between.
bool hasSystemColors(document::Reader &reader, nib::Builder &builder) {
  const document::Head &head = builder.getPass().head;
  if (head.hasToolsVersion && !head.isNewerThan(LastSystemColorVersion))
    return true;
  if (!head.hasToolsVersion || head.toolsVersion < FirstDocumentColorVersion)
    reader.refuseElement("with these colors of this version of Xcode is not "
                         "supported");
  return false;
}

resources::Object *makeBackgroundColor(document::Reader &reader,
                                       nib::Builder &builder) {
  const document::Node *node = reader.child("color", "backgroundColor");
  const bool white = node && isCalibratedGray(*node, 1, builder);
  // readColor() reads the attributes of the element in any case.
  resources::Object *color = readColor(reader, "backgroundColor", builder);
  if (white && hasSystemColors(reader, builder))
    return makeSystemColor(reader, "textBackgroundColor", builder);
  return color;
}

// The color of the document for the pointer of the text; null for the default.
resources::Object *makeInsertionPointColor(document::Reader &reader,
                                           nib::Builder &builder) {
  const document::Node *node = reader.child("color", "insertionPointColor");
  const bool black = node && isCalibratedGray(*node, 0, builder);
  // readColor() reads the attributes of the element in any case.
  resources::Object *color = readColor(reader, "insertionPointColor", builder);
  return black && hasSystemColors(reader, builder) ? nullptr : color;
}

resources::Object *makeSharedData(document::Reader &reader,
                                  nib::Builder &builder) {
  resources::Object *data = builder.getGraph().make("NSTextViewSharedData",
                                                    "NSTextViewSharedData");
  const bool selectable = reader.flag("selectable", true);
  const bool editable = reader.flag("editable", true);
  const bool richText = reader.flag("richText", true);
  const bool graphics = reader.flag("importsGraphics", true);
  Flags flags(SharedAlways);
  flags.set(Selectable, selectable);
  // Only selectable text is editable, and only rich text has graphics.
  flags.set(Editable, selectable && editable);
  flags.set(RichText, richText);
  flags.set(ImportsGraphics, richText && graphics);
  flags.set(DrawsBackground, reader.flag("drawsBackground", true));
  for (const auto &option : Options)
    flags.set(option.mask, reader.flag(option.attribute, false));
  const document::Choice styles[] = {
      {"panel", 1}, {"bar", 2}, {"none", 0}, {nullptr, 0}};
  const int64_t find = reader.choice("findStyle", styles, 0);
  flags.set(UsesFindPanel, find == 1);
  data->setBoolean("NSAutomaticTextCompletionDisabled",
                   !reader.flag("textCompletion", true));
  data->setInteger("NSFlags", flags.value());
  data->setInteger(
      "NSMoreFlags",
      reader.flag("allowsCharacterPickerTouchBarItem", true) ? 1 : 3);
  data->setInteger("NSTextCheckingTypes", 0);
  data->setObject("NSMarkedAttributes", nullptr);
  data->setObject("NSBackgroundColor", makeBackgroundColor(reader, builder));
  data->setObject("NSSelectedAttributes",
                  makeSelectedAttributes(reader, builder));
  resources::Object *insertion = makeInsertionPointColor(reader, builder);
  data->setObject("NSInsertionColor",
                  insertion ? insertion
                            : makeInsertionColor(reader, builder));
  data->setObject("NSLinkAttributes", makeLinkAttributes(reader, builder));
  data->setObject("NSDefaultParagraphStyle", nullptr);
  data->setObject("NSTextFinder", nullptr);
  data->setInteger("NSPreferredTextFinderStyle", find);
  data->setObject("NSTextHighlightAttributes", nullptr);
  data->setInteger("NSWritingToolsFlags", 256);
  return data;
}

// The minimum size is not in the output as long as the view has it. Apple's
// ibtool raises the maximum to the sizes that the views have before it places
// them, those of the document, and to that of the scroll view. A text view
// that follows the width of its clip view grows with it on the way. The
// maximum is left out if the text view has that size in the end.
void setMaximumSize(document::Reader &reader, resources::Object &object,
                    bool horizontally, bool vertically,
                    nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  const document::Node &clipView = *node.getParent()->getParent();
  const nib::Frames &frames = builder.getPass().frames;
  const nib::Rect *frame = builder.findFrame(node);
  const nib::Rect *text = frames.find(node);
  const nib::Rect *clip = frames.find(clipView);
  const nib::Rect *scroll = builder.findFrame(*clipView.getParent());
  double minWidth = 0, minHeight = 0;
  readSize(reader, "minSize", minWidth, minHeight, builder);
  double width = 0, height = 0;
  if (!readSize(reader, "maxSize", width, height, builder) || !text ||
      !clip || !scroll) {
    reader.refuseElement("needs a maximum size");
    return;
  }
  // A view of a fixed height that does not keep the one of the scroll view
  // gets another output, as one that is lower than its minimum or, from macOS
  // 15.0 on, higher than its maximum.
  if (!vertically) {
    const bool later = builder.getViewTarget() >= target::Version(15, 0);
    if (text->height > frame->height ||
        (later && text->height < frame->height))
      reader.refuseElement("of another height than its scroll view is not "
                           "supported without verticallyResizable");
    if (minHeight > frame->height)
      reader.refuseElement("with a minimum height above its own is not "
                           "supported");
    if (later && height < frame->height)
      reader.refuseElement("with a maximum height below its own is not "
                           "supported");
  }
  bool given = false;
  const uint32_t mask = readAutoresizingMask(reader, builder, given);
  const bool follows = !horizontally && (mask & WidthSizable);
  // With flexible margins beside it, how far such a view grows is not known.
  if (follows && (mask & (FlexibleMinX | FlexibleMaxX)))
    reader.refuseElement("with this autoresizing mask is not supported");
  double least = std::max({text->width, clip->width, scroll->width});
  const double tallest = std::max(clip->height, scroll->height);
  if (follows)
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
  const ViewClass view = {readFocusRing(reader), 250, 250, false};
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
  StoredText stored = {std::string(), true};
  object.setObject("NSTextContainer",
                   makeContainer(reader, object, stored, frame->width,
                                 nonContiguous, builder));
  object.setObject("NSSharedData", makeSharedData(reader, builder));
  const bool horizontally = reader.flag("horizontallyResizable", false);
  Flags flags(TextViewAlways);
  flags.set(HorizontallyResizable, horizontally);
  const bool vertically = readVerticallyResizable(reader, builder);
  // Apple's ibtool gives such a view another height.
  if (horizontally && !vertically)
    reader.refuseElement("that is only horizontally resizable is not "
                         "supported");
  flags.set(VerticallyResizable, vertically);
  if (!stored.text.empty() &&
      (horizontally ||
       (vertically && !surelyFits(stored, frame->width, frame->height))))
    reader.refuseElement("with an attributed text that may not fit is not "
                         "supported");
  object.setInteger("NSTVFlags", flags.value());

  setMaximumSize(reader, object, horizontally, vertically, builder);
  object.setObject("NSDelegate", nullptr);
  resources::Object *color = readColor(reader, "textColor", builder);
  if (!color && hasSystemColors(reader, builder))
    color = makeSystemColor(reader, "textColor", builder);
  // A text has colors of its own.
  if (color && stored.text.empty())
    object.setObject("NSTextViewTextColor", color);
}

} // namespace appkit
