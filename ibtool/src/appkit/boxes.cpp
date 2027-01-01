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

// NSBox.

#include "appkit/elements.h"

#include "appkit/colors.h"
#include "appkit/controls.h"
#include "appkit/fonts.h"
#include "appkit/inspector-connectors.h"
#include "appkit/views.h"
#include "nib/localized-text.h"

namespace appkit {

namespace {

// The cell of the title, which a separator does not show.
resources::Object *makeTitleCell(document::Reader &reader,
                                 resources::Object *title,
                                 nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *cell =
      graph.make("NSTextFieldCell", "NSTextFieldCell");
  cell->setInteger("NSCellFlags", CellAlways);
  cell->setInteger("NSCellFlags2", 0x8000000); // centered
  cell->setObject("NSContents", title);
  cell->setObject("NSSupport", makeSystemFont(".AppleSystemUIFont", 11,
                                              3100, builder));
  if (!builder.isOldStoryboard())
    cell->setObject("NSControlView", nullptr);
  cell->setObject("NSBackgroundColor",
                  makeSystemColor(reader, "textBackgroundColor", builder));
  cell->setObject("NSTextColor",
                  makeSystemColor(reader, "labelColor", builder));
  return cell;
}

// Whether a view in 'content' keeps another distance to its bottom or left
// edge, or another size, when 'content' changes its size.
bool hasMovingSubview(const document::Node &content, bool width, bool height) {
  const document::Node *list = document::findChild(content, "subviews", "");
  if (!list)
    return false;
  for (const document::Node *child : list->getChildren()) {
    const document::Node *mask = document::findChild(
        *child, "autoresizingMask", "autoresizingMask");
    if (!mask)
      continue;
    const auto has = [&](const char *flag) {
      const std::string *value = document::findValue(*mask, flag);
      return value && *value == "YES";
    };
    if ((width && (has("flexibleMinX") || has("widthSizable"))) ||
        (height && (has("flexibleMinY") || has("heightSizable"))))
      return true;
  }
  return false;
}

// The height that a title above a primary box takes from its content.
const double TitleHeight = 12;

// The widest border and largest corner that were measured.
const double MaximumBorderWidth = 20;
const double MaximumCornerRadius = 50;

// Apple's ibtool sets the flag of a box that does not resize its subviews at
// runtime.
void addAttributes(document::Reader &reader, resources::Object &box,
                   nib::Builder &builder) {
  if (reader.flag("autoresizesSubviews", true))
    return;
  resources::Graph &graph = builder.getGraph();
  resources::Object *values = graph.list("NSArray");
  values->append(graph.boolean(false));
  resources::Object *paths = graph.list("NSArray");
  paths->append(graph.text("NSString", "autoresizesSubviews"));
  addRuntimeAttributeConnector(reader.getNode(), box, *values, *paths,
                               builder);
}

void fillSeparator(document::Reader &reader, resources::Object &object,
                   const ViewClass &view, nib::Builder &builder) {
  fillViewKeys(reader, object, view, builder);
  if (reader.child("view", "contentView"))
    reader.refuseElement("that separates and has a content view is not "
                         "supported");
  resources::Graph &graph = builder.getGraph();
  // Without another priority, a separator hugs its thickness.
  const nib::Rect *frame = builder.findFrame(reader.getNode());
  // From macOS 15.0 on, Apple's ibtool leaves this to the system.
  if (builder.getViewTarget() < target::Version(15, 0) &&
      frame && reader.integer("horizontalHuggingPriority", 250) == 250 &&
      reader.integer("verticalHuggingPriority", 250) == 250)
    object.setObject("NSHuggingPriority",
                     graph.text("NSString", frame->width < frame->height
                                                ? "{750, 250}"
                                                : "{250, 750}"));
  object.setObject("NSOffsets", graph.text("NSString", "{5, 5}"));
  object.setObject(
      "NSTitleCell",
      makeTitleCell(reader, graph.text("NSString", "Title"), builder));
  object.setInteger("NSBorderType", 3);
  object.setInteger("NSBoxType", 2);
  object.setInteger("NSTitlePosition", 2);
  object.setBoolean("NSTransparent", false);
}

} // unnamed namespace

void fillBox(document::Reader &reader, resources::Object &object,
             nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  const ViewClass view = {readFocusRing(reader), 250, 250, true};
  addAttributes(reader, object, builder);
  // Its view is the subview of the box.
  reader.child("view", "contentView");
  const document::Choice types[] = {
      {"primary", 0}, {"separator", 2}, {"custom", 4}, {nullptr, 0}};
  const int64_t type = reader.choice("boxType", types, 0);
  if (type == 2) {
    fillSeparator(reader, object, view, builder);
    return;
  }

  const document::Choice borders[] = {
      {"none", 0}, {"line", 1}, {"bezel", 2}, {"groove", 3}, {nullptr, 0}};
  const document::Choice positions[] = {
      {"noTitle", 0}, {"atTop", 2}, {nullptr, 0}};
  const int64_t border = reader.choice("borderType", borders, 3);
  const int64_t position = reader.choice("titlePosition", positions, 2);
  const double width = reader.number("borderWidth", 1);
  const double radius = reader.number("cornerRadius", 0);
  if (width < 0 || width > MaximumBorderWidth)
    reader.refuse("borderWidth");
  if (radius < 0 || radius > MaximumCornerRadius)
    reader.refuse("cornerRadius");
  const bool transparent = reader.flag("transparent", false);

  // Apple's ibtool places the content view itself: inside of the border of a
  // custom box, and below the title of a primary one.
  const nib::Rect *frame = builder.getPass().frames.find(node);
  const document::Node *content = reader.child("view", "contentView");
  if (!content) {
    reader.refuseElement("without a content view is not supported");
  } else if (frame) {
    const double inset = type == 4 && border != 0 ? width : 0;
    const double title = type == 0 && position ? TitleHeight : 0;
    const nib::Rect inner = {inset, inset, frame->width - 2 * inset,
                             frame->height - 2 * inset - title};
    if (inner.width < 0 || inner.height < 0)
      reader.refuseElement("too small for its content view is not supported");
    builder.setFrame(*content, inner);
    // Constraints were ordered by the frames of the document.
    const nib::Rect *given = builder.getPass().frames.find(*content);
    if (!given && builder.isLaidOut(node)) {
      reader.refuseElement("with constraints needs the frame of its content "
                           "view");
    } else if (given && hasMovingSubview(*content,
                                         given->width != inner.width,
                                         given->height != inner.height)) {
      // Apple's ibtool resizes them with the content view, measured
      // with a line border around a content view 6 points smaller.
      reader.refuseElement("with views that resize in a content view of "
                           "another size is not supported");
    } else if (given &&
        ((builder.isLaidOut(*content) &&
          (given->width != inner.width || given->height != inner.height)) ||
         (builder.isLaidOut(node) &&
          (given->x != inner.x || given->y != inner.y ||
           given->width != inner.width || given->height != inner.height))))
      reader.refuseElement("with constraints in a content view of another "
                           "size is not supported");
  }
  fillViewKeys(reader, object, view, builder);
  // Of a content view of a class of its own, it is not written. With
  // clipsToBounds="YES" the view has it already.
  if (content && builder.isOldStoryboard() &&
      !document::findValue(*content, "customClass")) {
    const std::string *clips = document::findValue(*content, "clipsToBounds");
    if (resources::Object *inner = builder.findObject(*content))
      if (!clips || *clips != "YES")
        inner->setBoolean("NSViewClipsToBoundsKeyName", true);
  }

  resources::Graph &graph = builder.getGraph();
  object.setObject("NSOffsets", graph.text("NSString", "{0, 0}"));
  object.setObject(
      "NSTitleCell",
      makeTitleCell(reader,
                    nib::makeLocalizedText(builder, node, "title",
                                           reader.string("title", "")),
                    builder));
  if (content)
    object.setObject("NSContentView", builder.findObject(*content));
  object.setInteger("NSBorderType", border);
  object.setInteger("NSBoxType", type);
  object.setInteger("NSTitlePosition", position);
  object.setBoolean("NSTransparent", false);
  if (transparent) {
    if (type != 4)
      reader.refuse("transparent");
    object.setBoolean("NSFullyTransparent", true);
  }
  // A primary box has its own look: Apple's ibtool leaves these out.
  resources::Object *edge = readColor(reader, "borderColor", builder);
  resources::Object *fill = readColor(reader, "fillColor", builder);
  if (type == 4) {
    if (edge)
      object.setObject("NSBorderColor2", edge);
    if (fill)
      object.setObject("NSFillColor2", fill);
    if (width != 1)
      object.setObject("NSBorderWidth2", graph.real(width));
    if (radius != 0)
      object.setNumber("NSCornerRadius2", radius);
  }
  object.setBoolean("IBNSBoxIsUsingDocumentContentView", true);
}

} // namespace appkit
