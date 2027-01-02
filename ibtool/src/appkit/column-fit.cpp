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

// Which columns of a table Apple's ibtool makes narrower.

#include "appkit/column-fit.h"

#include <algorithm>
#include <cmath>

namespace appkit {

namespace {

// Takes 'amount' off the columns that follow their table, down to their
// smallest widths: "uniform" shares it, "sequential" starts with the last one,
// "none" and "reverseSequential" with the first one, and the two "ColumnOnly"
// styles take one column. False where that was not measured, such as a column
// with a fraction that reaches its smallest width.
bool narrowColumns(std::vector<ColumnNote> &columns, int64_t columnStyle,
                   double amount) {
  std::vector<ColumnNote *> following;
  for (ColumnNote &column : columns)
    if (column.resizing & FollowsTable)
      following.push_back(&column);
  if (following.empty())
    return true;
  if (columnStyle == LastColumnOnly || columnStyle == SequentialStyle)
    std::reverse(following.begin(), following.end());
  if (columnStyle == LastColumnOnly || columnStyle == FirstColumnOnly)
    following.resize(1);
  bool measured = true;
  const auto take = [&measured](ColumnNote &column, double wanted) {
    const double room = column.width - column.narrower - column.least;
    const double written = column.written - column.narrower - column.least;
    // Apple's ibtool then ends at other widths than the rounded or the
    // written ones give.
    if ((column.written != std::floor(column.written) ||
         column.least != std::floor(column.least)) &&
        wanted > std::min(room, written))
      measured = false;
    const double taken = std::max(0.0, std::min(wanted, room));
    column.narrower += taken;
    return taken;
  };
  if (columnStyle != UniformStyle) {
    for (ColumnNote *column : following)
      amount -= take(*column, amount);
    return measured;
  }
  while (amount > 0 && !following.empty()) {
    // The first columns take one more of what does not divide.
    const double count = static_cast<double>(following.size());
    const double share = std::floor(amount / count);
    double rest = amount - share * count;
    std::vector<ColumnNote *> open;
    for (ColumnNote *column : following) {
      const double wanted = share + (rest > 0 ? 1 : 0);
      rest -= 1;
      const double taken = take(*column, wanted);
      amount -= taken;
      if (taken == wanted)
        open.push_back(column);
      else if (columns.size() > 2)
        return false;
    }
    following.swap(open);
  }
  return measured;
}

} // unnamed namespace

// The bits 21 and 22 of NSTvFlags say whether the columns fit into a table of
// 'width': 1 narrower, 2 exactly. Narrower columns keep their widths, except
// with "uniform" in a table with "columnResizing" off, which stretches them.
// Columns that fit with the plain style and not with another one get narrower
// by the difference. That was measured where the document gives the table the
// width of the content view; 'placed' says that it does not. For columns that
// stay too wide, Apple's ibtool makes the table wider and shows the horizontal
// scroller, which is refused.
uint32_t readColumnFit(document::Reader &reader,
                       std::vector<ColumnNote> &columns, double width,
                       double spacing, int64_t style, int64_t highlight,
                       int64_t columnStyle, bool resizing, bool placed) {
  if (columns.empty()) {
    reader.refuseElement("without a column is not supported");
    return 0;
  }
  const auto refuse = [&reader]() {
    reader.refuseElement("whose columns Apple's ibtool would resize is not "
                         "supported");
    return 0u;
  };
  const auto sum = [&columns, spacing]() {
    double total = 0;
    for (const ColumnNote &column : columns)
      total += column.width - column.narrower;
    return total + (columns.size() - 1) * spacing;
  };
  // The room that the style takes.
  const double room = style == PlainStyle       ? spacing
                      : style == FullWidthStyle ? StyleRoom
                                                : StyleRoom + 2 * StyleInset;
  // Without a style in the document and without the highlight of a source
  // list, Apple's ibtool takes the room of an inset style first, and then
  // that of the full width.
  const bool automatic =
      style == AutomaticStyle && highlight != SourceListHighlight;
  const double excess = sum() + room - width;
  if (excess < 0) {
    if (!resizing && columnStyle == UniformStyle)
      return refuse();
    return 1;
  }
  if (excess == 0)
    return automatic ? refuse() : 2;
  // The columns need the plain style to fit and another style not to.
  if (placed || (!resizing && columnStyle == UniformStyle) ||
      sum() + spacing > width ||
      !narrowColumns(columns, columnStyle, room - spacing))
    return refuse();
  const double needed = sum() + room;
  if (needed > width || (automatic && needed == width))
    return refuse();
  return needed == width ? 2 : 1;
}

} // namespace appkit
