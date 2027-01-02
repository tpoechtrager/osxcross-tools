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

// The bits of NSTvFlags that say how the columns fit into the table: 1
// narrower, 2 exactly. Notes in 'columns' how much narrower Apple's ibtool
// makes them, and refuses what was not measured. 'placed' says that the
// document does not give the table the width of the content view.
uint32_t readColumnFit(document::Reader &reader,
                       std::vector<ColumnNote> &columns, double width,
                       double spacing, int64_t style, int64_t highlight,
                       int64_t columnStyle, bool resizing, bool placed);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_COLUMN_FIT_H
