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
#include "appkit/views.h"

namespace appkit {

namespace {

// The title of a box without one, which a separator does not show.
resources::Object *makeTitleCell(document::Reader &reader,
                                 nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  resources::Object *cell =
      graph.make("NSTextFieldCell", "NSTextFieldCell");
  cell->setInteger("NSCellFlags", CellAlways);
  cell->setInteger("NSCellFlags2", 0x8000000); // centered
  cell->setObject("NSContents", graph.text("NSString", "Title"));
  cell->setObject("NSSupport", makeSystemFont(".AppleSystemUIFont", 11,
                                              3100, builder));
  cell->setObject("NSControlView", nullptr);
  cell->setObject("NSBackgroundColor",
                  makeSystemColor(reader, "textBackgroundColor", builder));
  cell->setObject("NSTextColor",
                  makeSystemColor(reader, "labelColor", builder));
  return cell;
}

} // unnamed namespace

void fillBox(document::Reader &reader, resources::Object &object,
             nib::Builder &builder) {
  // Only separators are measured.
  reader.expect("boxType", "separator");
  const ViewClass view = {0, 250, 250, true};
  fillViewKeys(reader, object, view, builder);
  resources::Graph &graph = builder.getGraph();
  object.setObject("NSOffsets", graph.text("NSString", "{5, 5}"));
  object.setObject("NSTitleCell", makeTitleCell(reader, builder));
  object.setInteger("NSBorderType", 3);
  object.setInteger("NSBoxType", 2);
  object.setInteger("NSTitlePosition", 2);
  object.setBoolean("NSTransparent", false);
}

} // namespace appkit
