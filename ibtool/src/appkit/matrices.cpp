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

// NSMatrix of radio buttons.

#include <cmath>
#include <vector>

#include "appkit/colors.h"
#include "appkit/controls.h"
#include "appkit/elements.h"
#include "appkit/views.h"

namespace appkit {

namespace {

// The bits of NSMatrixFlags besides the mode.
const uint32_t AllowsEmptySelection = 0x10000000;
const uint32_t SelectionByRect = 0x4000000;
const uint32_t DrawsBackground = 0x1000000;
const uint32_t AutosizesCells = 0x800000;

// A <size> of the matrix as a string; {0, 0} without it.
resources::Object *readSize(document::Reader &reader, const char *key,
                            nib::Builder &builder) {
  double width = 0, height = 0;
  if (const document::Node *node = reader.child("size", key)) {
    document::Reader size(*node, builder.getPass().problems);
    width = size.number("width", 0);
    height = size.number("height", 0);
    // Others are not measured.
    if (width < 0 || height < 0 || width != std::floor(width) ||
        height != std::floor(height))
      size.refuseElement("with this size is not supported");
  }
  return builder.getGraph().text("NSString", formatSize(width, height));
}

// The buttons of the columns, row by row, and the number of columns.
std::vector<const document::Node *>
readCells(document::Reader &reader, size_t &columns, nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  std::vector<std::vector<const document::Node *>> cells;
  if (const document::Node *list = reader.child("cells", "")) {
    document::Reader entry(*list, problems);
    for (const document::Node *column : list->getChildren()) {
      if (column->getName() != "column")
        continue; // reported as unread
      document::Reader own(*column, problems);
      cells.push_back({});
      for (const document::Node *cell : column->getChildren())
        if (cell->getName() == "buttonCell")
          cells.back().push_back(cell);
    }
  }
  columns = cells.size();
  bool even = !cells.empty() && !cells.front().empty();
  for (const auto &column : cells)
    even = even && column.size() == cells.front().size();
  std::vector<const document::Node *> result;
  if (!even) {
    reader.refuseElement("needs columns of the same number of button cells");
    return result;
  }
  for (size_t row = 0; row < cells.front().size(); ++row)
    for (const auto &column : cells)
      result.push_back(column[row]);
  return result;
}

} // unnamed namespace

void fillMatrix(document::Reader &reader, resources::Object &object,
                nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  CellLook look;
  look.values = CellValues{0, 0, 0, false, true, false, false, false};
  look.idleMask = 0;
  look.writingDirection = 0;
  const ViewClass view = {0, 250, 750, false};
  fillControlKeys(reader, object, look, view, builder);
  if (reader.has("identifier"))
    object.setObject("NSReuseIdentifierKey",
                     graph.text("NSString", reader.text("identifier", "")));

  resources::Object *generated = graph.make("NSActionCell", "NSActionCell");
  generated->setInteger("NSCellFlags", 32);
  generated->setInteger("NSCellFlags2", 8192);
  object.setObject("NSCell", generated);
  object.setBoolean("NSCellIsDiscardable", true);

  const document::Choice modes[] = {{"radio", 0x40000000},
                                    {"highlight", 0x80000000},
                                    {"list", 0x20000000},
                                    {"track", 0},
                                    {nullptr, 0}};
  Flags flags(static_cast<uint32_t>(
      reader.choice("mode", modes, 0x40000000)));
  flags.set(AllowsEmptySelection, reader.flag("allowsEmptySelection", true));
  flags.set(SelectionByRect, reader.flag("selectionByRect", true));
  flags.set(AutosizesCells, reader.flag("autosizesCells", true));
  flags.set(DrawsBackground, reader.flag("drawsBackground", false));
  object.setInteger("NSMatrixFlags", static_cast<int32_t>(flags.value()));
  if (reader.flag("autorecalculatesCellSize", false))
    object.setBoolean("NSAutorecalculatesCellSize", true);

  object.setObject("NSCellSize", readSize(reader, "cellSize", builder));
  object.setObject("NSIntercellSpacing",
                   readSize(reader, "intercellSpacing", builder));
  if (resources::Object *color =
          readColor(reader, "backgroundColor", builder))
    object.setObject("NSBackgroundColor", color);
  object.setObject("NSCellBackgroundColor",
                   makeSystemColor(reader, "controlColor", builder));
  object.setObject("NSCellClass", graph.text("NSString", "NSActionCell"));

  if (const document::Node *prototype =
          reader.child("buttonCell", "prototype")) {
    builder.setParent(*prototype, &object);
    object.setObject("NSProtoCell", builder.compile(*prototype));
  } else {
    reader.refuseElement("without a prototype is not supported");
  }

  size_t columns = 0;
  const std::vector<const document::Node *> cells =
      readCells(reader, columns, builder);
  resources::Object *list = graph.list("NSMutableArray");
  for (const document::Node *cell : cells) {
    builder.setParent(*cell, &object);
    if (resources::Object *button = builder.compile(*cell))
      list->append(button);
  }
  object.setObject("NSCells", list);
  object.setInteger("NSNumRows", columns ? cells.size() / columns : 0);
  object.setInteger("NSNumCols", columns);
  object.setInteger("NSSelectedRow", -1);
  object.setInteger("NSSelectedCol", -1);
}

} // namespace appkit
