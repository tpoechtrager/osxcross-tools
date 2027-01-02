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

#ifndef OSXCROSS_IBTOOL_APPKIT_TABLES_H
#define OSXCROSS_IBTOOL_APPKIT_TABLES_H

// What a scroll view does for the table in it.

#include <cstddef>
#include <cstdint>
#include <string>

#include "nib/builder.h"

namespace appkit {

// NSTableViewStyle, 0 for none in the document.
const int64_t AutomaticStyle = 0;
const int64_t FullWidthStyle = 1;
const int64_t InsetStyle = 2;
const int64_t SourceListStyle = 3;
const int64_t PlainStyle = 4;

// The room of the other styles than the plain one, beside the columns and
// their spacing. The styles with insets have the inset on both sides too.
const double StyleRoom = 12;
const double StyleInset = 10;

// Bits of NSResizingMask.
const uint32_t FollowsTable = 1;
const uint32_t UserResizable = 2;

// What a table and its column need of a <tableColumn>, read once by the table.
// The layout takes 'width', a whole number; the NIB can have 'written', the
// width of the document. Apple's ibtool can make the column narrower than
// that, by 'narrower', or wider where that is negative.
struct ColumnNote : nib::Note {
  std::string identifier;
  double width = 0;
  double written = 0;
  double least = 0;
  double most = 0;
  double narrower = 0;
  uint32_t resizing = 0;
};

// Reads and checks the column at 'position' of its table.
ColumnNote readColumn(const document::Node &column, size_t position,
                      nib::Builder &builder);

// What a table says to its scroll view: the height of a row and its spacing.
struct RowNote : nib::Note {
  explicit RowNote(double line) : line(line) {}
  double line;
};

// Whether the element is a table view or an outline view.
bool isTable(const document::Node &node);

// The table in the <subviews> of a clip view, null without one.
const document::Node *findTable(const document::Node &clipView);

// Places the table and its header in the content view, whose frame is
// 'content': the header at the top, the table in the rest. 'header' is null
// for a table without one.
void placeTable(const document::Node &table, const document::Node *header,
                const nib::Rect &content, nib::Builder &builder);

// The clip view of a table header, which no element stands for.
resources::Object *makeHeaderClip(const nib::Rect &frame,
                                  resources::Object &scrollView,
                                  nib::Builder &builder);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_TABLES_H
