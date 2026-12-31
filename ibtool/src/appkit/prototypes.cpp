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

// Where the prototype views of a table are.

#include "appkit/prototypes.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace appkit {

namespace {

bool isSet(const document::Node &node, const char *attribute) {
  const std::string *value = document::findValue(node, attribute);
  return value && *value == "YES";
}

// The frames of the subviews of a view that gets 'delta' points wider, as
// their autoresizing masks say.
void resizeSubviews(const document::Node &view, double delta,
                    ReusableView &prototype, nib::Builder &builder) {
  const document::Node *list = document::findChild(view, "subviews", "");
  if (!list || !delta)
    return;
  for (const document::Node *child : list->getChildren()) {
    document::Reader reader(*child, builder.getPass().problems);
    const document::Node *mask =
        document::findChild(*child, "autoresizingMask", "autoresizingMask");
    const nib::Rect *frame = builder.findFrame(*child);
    if (!mask || !frame || !isSet(*child, "fixedFrame")) {
      reader.refuseElement("in a prototype view whose width Apple's ibtool "
                           "changes needs a fixed frame and an autoresizing "
                           "mask");
      continue;
    }
    const bool left = isSet(*mask, "flexibleMinX"),
               width = isSet(*mask, "widthSizable"),
               right = isSet(*mask, "flexibleMaxX");
    nib::Rect resized = *frame;
    if (width && !left && !right)
      resized.width += delta;
    else if (left && !width && !right)
      resized.x += delta;
    else if (left || width) {
      reader.refuseElement("with more than one flexible part in a prototype "
                           "view whose width Apple's ibtool changes is not "
                           "supported");
      continue;
    }
    if (resized.width < 0 ||
        (width && document::findChild(*child, "subviews", "")))
      reader.refuseElement("in a prototype view whose width Apple's ibtool "
                           "changes cannot be resized");
    prototype.frames.emplace_back(child, resized);
  }
}

} // unnamed namespace

std::vector<ReusableView> placePrototypes(const document::Node &table,
                                          const ColumnLayout &layout,
                                          nib::Builder &builder) {
  std::vector<ReusableView> prototypes;
  const document::Node *columns =
      document::findChild(table, "tableColumns", "");
  // A table in a prototype view is refused with that; what is in it is not
  // compiled, or each level would compile the levels below it again.
  if (!columns || builder.isPrototype())
    return prototypes;
  document::Problems &problems = builder.getPass().problems;
  const bool plain = layout.style == PlainStyle;
  const double extra = plain ? 0 : StyleRoom - layout.spacingWidth;
  const double inset = plain || layout.style == FullWidthStyle ? 0 : StyleInset;
  double x = std::floor(layout.spacingWidth / 2) + inset;
  // Below macOS 15.0 and without a style, the NIB of the table has only the
  // views of the first column further in. The NIBs of the prototypes have all
  // of them further in.
  const bool first =
      layout.style == AutomaticStyle &&
      builder.getPass().target.deployment < target::Version(15, 0);
  std::set<std::string> identifiers;
  for (size_t i = 0; i < columns->getChildren().size(); ++i) {
    const document::Node &column = *columns->getChildren()[i];
    double width = i < layout.columns.size()
                       ? layout.columns[i].width - layout.columns[i].narrower
                       : 0;
    if (i == 0)
      width += std::ceil(extra / 2);
    if (i + 1 == columns->getChildren().size())
      width += std::floor(extra / 2);
    double y = std::floor(layout.spacingHeight / 2);
    if (const document::Node *list =
            document::findChild(column, "prototypeCellViews", ""))
      for (const document::Node *view : list->getChildren()) {
        document::Reader reader(*view, problems);
        const nib::Rect *frame = builder.findFrame(*view);
        if (view->getName() != "tableCellView" || !frame) {
          reader.refuseElement("is not supported as a prototype view");
          continue;
        }
        // Apple's ibtool then gives the views another place.
        if (first && std::any_of(layout.columns.begin(), layout.columns.end(),
                                 [](const ColumnNote &note) {
                                   return note.written != note.width;
                                 }))
          reader.refuseElement("in a table without a style and with a column "
                               "width that has a fraction is not supported "
                               "below macOS 15.0");
        if (extra < 0 || frame->height != std::floor(frame->height) ||
            width != std::floor(width))
          reader.refuseElement("with such a size is not supported");
        ReusableView prototype;
        prototype.holder = &column;
        prototype.view = view;
        const std::string *identifier =
            document::findValue(*view, "identifier");
        if (identifier && !identifier->empty())
          prototype.identifier = *identifier;
        else if (i < layout.columns.size())
          prototype.identifier = layout.columns[i].identifier;
        if (!identifiers.insert(prototype.identifier).second)
          reader.refuseElement("with the identifier of another prototype "
                               "view is not supported");
        resizeSubviews(*view, width - frame->width, prototype, builder);
        const nib::Rect place{x, y, width, frame->height};
        prototype.frames.emplace_back(view, place);
        y += frame->height + layout.spacingHeight;
        for (const auto &placed : prototype.frames)
          builder.setFrame(*placed.first, placed.second);
        if (first && i)
          builder.setFrame(*view, nib::Rect{place.x - inset, place.y,
                                            place.width, place.height});
        prototypes.push_back(std::move(prototype));
      }
    x += width + layout.spacingWidth;
  }
  checkReusableViews(prototypes, builder);
  return prototypes;
}

} // namespace appkit
