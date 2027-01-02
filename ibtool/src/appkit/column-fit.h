/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_APPKIT_COLUMN_FIT_H
#define OSXCROSS_IBTOOL_APPKIT_COLUMN_FIT_H

// How the columns of a table fit into it.

#include <cstdint>
#include <vector>

#include "appkit/tables.h"

namespace appkit {

// NSColumnAutoresizingStyle.
const int64_t UniformStyle = 1;
const int64_t SequentialStyle = 2;
const int64_t LastColumnOnly = 4;
const int64_t FirstColumnOnly = 5;

// NSTableViewSelectionHighlightStyle.
const int64_t RegularHighlight = 0;
const int64_t SourceListHighlight = 1;

// The widths of a table and of its content view in the document, and that of
// the content view in the NIB, which the table gets. With the spacing of its
// columns, and whether the scroll view has a border.
struct ColumnRoom {
  double before, shown, width, spacing;
  bool bordered;
};

// The bits of NSTvFlags that say how the columns fit into the table: 1
// narrower, 2 exactly. Notes in 'columns' how much narrower (negative: wider)
// Apple's ibtool makes them, and refuses what was not measured.
uint32_t readColumnFit(document::Reader &reader,
                       std::vector<ColumnNote> &columns,
                       const ColumnRoom &table, int64_t style,
                       int64_t highlight, int64_t columnStyle, bool resizing);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_COLUMN_FIT_H
