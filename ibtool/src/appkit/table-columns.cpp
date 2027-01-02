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

// NSTableColumn and NSTableHeaderCell.

#include "appkit/elements.h"

#include <cfloat>
#include <cmath>
#include <string>

#include "appkit/colors.h"
#include "appkit/controls.h"
#include "appkit/flags.h"
#include "appkit/fonts.h"
#include "appkit/tables.h"
#include "nib/localized-text.h"

namespace appkit {

namespace {

// Bits of NSCellFlags of a header cell: always, bordered and cut off.
const uint32_t HeaderFlags = CellAlways | 0x800000 | 0x40;
// Bits of NSCellFlags2: the alignment, and a line that is truncated at its end.
const uint32_t HeaderRight = 0x4000000;
const uint32_t HeaderCenter = 0x8000000;
const uint32_t HeaderNatural = 0x10000000;
const uint32_t HeaderTail = 0x800;

// Larger numbers were not measured, but for the largest width, which some
// documents set to that of a float.
const double LargestWidth = 100000;
const double NearlyLargestFloat = 3.402823e+38;

// Below this macOS, Apple's ibtool writes the rounded width of a column.
const target::Version WrittenWidths(15, 0);

// Apple's ibtool writes the font of its own for a header cell, whatever the
// document says.
void skipHeaderFont(document::Reader &cell, nib::Builder &builder) {
  if (const document::Node *node = cell.child("font", "font")) {
    document::Reader font(*node, builder.getPass().problems);
    const std::string name = font.text("metaFont", "");
    if (name != "smallSystem" && name != "system" && name != "controlContent")
      font.refuse("metaFont");
    // Measured with this size only.
    if (name == "controlContent")
      font.expect("size", "11");
  }
}

resources::Object *makeHeaderCell(document::Reader &column,
                                  nib::Builder &builder) {
  const document::Node *node = column.child("tableHeaderCell", "headerCell");
  if (!node) {
    column.refuseElement("without a header cell is not supported");
    return nullptr;
  }
  document::Reader cell(*node, builder.getPass().problems);
  cell.expect("lineBreakMode", "truncatingTail");
  cell.expect("borderStyle", "border");
  const document::Choice alignments[] = {
      {"natural", HeaderNatural}, {"left", 0},
      {"right", HeaderRight},     {"center", HeaderCenter},
      {nullptr, 0}};
  Flags flags2(HeaderTail);
  flags2.set(static_cast<uint32_t>(
      cell.choice("alignment", alignments, HeaderNatural)));
  const std::string title = cell.string("title", "");
  skipHeaderFont(cell, builder);

  resources::Graph &graph = builder.getGraph();
  resources::Object *object =
      graph.make("NSTableHeaderCell", "NSTableHeaderCell");
  object->setInteger("NSCellFlags", Flags(HeaderFlags).value());
  object->setInteger("NSCellFlags2", flags2.value());
  object->setObject("NSContents",
                    title.empty()
                        ? graph.text("NSString", "")
                        : nib::makeLocalizedText(builder, column.getNode(),
                                                 "headerCell.title", title));
  object->setObject("NSSupport", makeHeaderFont(builder));
  // Without one of them, Apple's ibtool writes other colors.
  resources::Object *background = readColor(cell, "backgroundColor", builder);
  resources::Object *text = readColor(cell, "textColor", builder);
  if (!background || !text)
    cell.refuseElement("without its two colors is not supported");
  object->setObject("NSBackgroundColor", background);
  object->setObject("NSTextColor", text);
  object->setInteger("NSControlBorderShape", 2);
  return object;
}

// The sort descriptor of a column, null without one.
resources::Object *makeSortDescriptor(document::Reader &column,
                                      nib::Builder &builder) {
  const document::Node *node =
      column.child("sortDescriptor", "sortDescriptorPrototype");
  if (!node)
    return nullptr;
  document::Reader sort(*node, builder.getPass().problems);
  const std::string key = sort.text("sortKey", "");
  const std::string selector = sort.text("selector", "");
  if (key.empty() || selector.empty())
    sort.refuseElement("needs a sort key and a selector");
  resources::Graph &graph = builder.getGraph();
  resources::Object *object =
      graph.make("NSSortDescriptor", "NSSortDescriptor");
  object->setObject("NSKey", graph.text("NSString", key));
  object->setBoolean("NSAscending", sort.flag("ascending", true));
  object->setObject("NSSelector", graph.text("NSString", selector));
  object->setBoolean("NSReverseNullOrder", false);
  return object;
}

// A width from 0 on. The largest width can also be that of a float, or what
// some documents write for it.
double readWidth(document::Reader &column, const char *attribute) {
  const double width = column.number(attribute, -1);
  const bool largest = std::string(attribute) == "maxWidth" &&
                       width >= NearlyLargestFloat &&
                       width <= static_cast<double>(FLT_MAX);
  if (largest || (width >= 0 && width <= LargestWidth))
    return width;
  // The caller rounds the value as a float, which not every number fits in.
  column.refuse(attribute);
  return 0;
}

// The whole number that Apple's ibtool lays a column out with: it rounds the
// width as a float, halves upwards.
double roundWidth(double width) {
  return std::floor(static_cast<double>(static_cast<float>(width)) + 0.5);
}

} // unnamed namespace

ColumnNote readColumn(const document::Node &column, size_t position,
                      nib::Builder &builder) {
  document::Reader reader(column, builder.getPass().problems);
  ColumnNote note;
  note.identifier = reader.text("identifier", "");
  if (note.identifier.empty())
    note.identifier =
        "AutomaticTableColumnIdentifier." + std::to_string(position);
  // Apple's ibtool moves a width into its range, and it writes 0 without a
  // largest one.
  note.written = readWidth(reader, "width");
  note.least = readWidth(reader, "minWidth");
  note.most = readWidth(reader, "maxWidth");
  note.width = roundWidth(note.written);
  if (note.written < note.least || note.width < note.least)
    reader.refuse("minWidth");
  if (note.written > note.most || note.width > note.most)
    reader.refuse("maxWidth");
  if (const document::Node *mask =
          reader.child("tableColumnResizingMask", "resizingMask")) {
    document::Reader sizing(*mask, builder.getPass().problems);
    Flags flags;
    flags.set(FollowsTable, sizing.yes("resizeWithTable"));
    flags.set(UserResizable, sizing.yes("userResizable"));
    note.resizing = flags.value();
  }
  return note;
}

void fillTableColumn(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder) {
  const document::Node &node = reader.getNode();
  resources::Graph &graph = builder.getGraph();
  resources::Object *table = builder.getParent(node);

  const auto *note = static_cast<const ColumnNote *>(builder.findNote(node));
  if (!note) {
    reader.refuseElement("outside of a table is not supported");
    return;
  }

  object.setObject("NSIdentifier", graph.text("NSString", note->identifier));
  const bool rounded = builder.getViewTarget() < WrittenWidths;
  const double width =
      (rounded ? note->width : note->written) - note->narrower;
  // Apple's ibtool writes 10 for a smaller width.
  if (note->width - note->narrower < note->least || width < 10 ||
      (note->narrower < 0 && width > note->most))
    reader.refuse("width");
  object.setNumber("NSWidth", width);
  // Apple's ibtool leaves out a smallest width of 0.
  if (note->least != 0)
    object.setNumber("NSMinWidth", note->least);
  object.setNumber("NSMaxWidth", note->most);
  if (resources::Object *header = makeHeaderCell(reader, builder))
    object.setObject("NSHeaderCell", header);

  const document::Node *cell = nullptr;
  for (const char *kind :
       {"textFieldCell", "comboBoxCell", "imageCell", "buttonCell"})
    if (!cell)
      cell = reader.child(kind, "dataCell");
  // Of the buttons, only check boxes were measured.
  if (cell && cell->getName() == "buttonCell") {
    const std::string *type = document::findValue(*cell, "type");
    if (!type || *type != "check")
      document::Reader(*cell, builder.getPass().problems).refuse("type");
  }
  if (cell) {
    builder.setParent(*cell, &object);
    builder.setSuperview(*cell, table);
    if (resources::Object *data = builder.compile(*cell)) {
      // Without a combo box around it, whatever "completes" says.
      if (cell->getName() == "comboBoxCell")
        data->setBoolean("NSAutomaticTextCompletionDisabled", true);
      object.setObject("NSDataCell", data);
    }
  } else {
    reader.refuseElement("without a text field, combo box, image or button "
                         "cell is not supported");
  }

  // The table has placed them.
  if (const document::Node *views = reader.child("prototypeCellViews", "")) {
    document::Reader all(*views, builder.getPass().problems);
    for (const document::Node *view : views->getChildren()) {
      builder.setParent(*view, &object);
      builder.compile(*view);
    }
  }

  if (note->resizing) {
    object.setInteger("NSResizingMask", note->resizing);
    object.setBoolean("NSIsResizeable", true);
  }
  if (reader.flag("editable", true))
    object.setBoolean("NSIsEditable", true);
  object.setObject("NSTableView", table);
  if (reader.has("headerToolTip"))
    object.setObject("NSHeaderToolTip",
                     nib::makeLocalizedText(
                         builder, node, "headerToolTip",
                         reader.text("headerToolTip", "")));
  if (resources::Object *sort = makeSortDescriptor(reader, builder))
    object.setObject("NSSortDescriptorPrototype", sort);
}

} // namespace appkit
