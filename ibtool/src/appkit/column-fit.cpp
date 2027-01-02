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

// Which columns of a table Apple's ibtool makes narrower or wider.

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

// Whether the columns whose width changed are between their limits.
bool isWithinLimits(const std::vector<ColumnNote> &columns) {
  for (const ColumnNote &column : columns) {
    if (column.narrower == 0)
      continue;
    for (const double width : {column.width - column.narrower,
                               column.written - column.narrower})
      if (!(width > column.least && width < column.most))
        return false;
  }
  return true;
}

// Gives the columns that follow their table 'amount' points more, or less if
// it is negative: each the same, and the first ones one more. Unequal parts of
// fewer points, or among more than two columns, come out differently in
// Apple's ibtool, and so does a width at a limit: false for those.
bool widenColumns(std::vector<ColumnNote> &columns, double amount) {
  std::vector<ColumnNote *> following;
  for (ColumnNote &column : columns)
    if (column.resizing & FollowsTable)
      following.push_back(&column);
  if (following.empty() || amount != std::floor(amount))
    return false;
  const double count = static_cast<double>(following.size());
  const double share = std::floor(amount / count);
  double rest = amount - share * count;
  if (rest != 0 && (count > 2 || (amount < 0 && count > 1)))
    return false;
  for (ColumnNote *column : following) {
    column->narrower -= share + (rest > 0 ? 1 : 0);
    rest -= 1;
  }
  return isWithinLimits(columns);
}

// Fits columns that already fit the table of the document to the content view:
// they get 'amount' points wider, or narrower if it is negative, by their
// resizing style. False where that was not measured.
bool fitColumns(std::vector<ColumnNote> &columns, int64_t columnStyle,
                double amount) {
  if (columnStyle == UniformStyle && amount >= 0)
    return widenColumns(columns, amount);
  if (columnStyle != UniformStyle && columnStyle != FirstColumnOnly &&
      columnStyle != LastColumnOnly)
    return false;
  if (amount < 0)
    return narrowColumns(columns, columnStyle, -amount) &&
           isWithinLimits(columns);
  ColumnNote *follower = nullptr;
  for (ColumnNote &column : columns)
    if ((column.resizing & FollowsTable) &&
        (!follower || columnStyle == LastColumnOnly))
      follower = &column;
  if (!follower || amount != std::floor(amount))
    return false;
  follower->narrower -= amount;
  return isWithinLimits(columns);
}

// The bits 21 and 22 of NSTvFlags say whether the columns fit into the table:
// 1 narrower, 2 exactly. Apple's ibtool first fits them into the width that the
// document gives the table, then into that of the content view:
//  - Columns that are too wide with the room of the style, and not with the
//    plain style, get narrower by the difference.
//  - Columns that then fill the table of the document exactly are fitted to the
//    content view by their resizing style. Without a style, that is done with
//    "uniform" only.
//    Without a border, the scroll view does not resize its content view, and
//    the room stays that of the style.
//  - Narrowed columns that are still too wide for the content view are fitted
//    to it as well. Without a style, the room of the content view is in both
//    cases that of the full width.
//  - With "columnResizing" off and "uniform", two or more columns are stretched
//    or narrowed to fill both.
//  - Other columns keep their widths.
// A content view that is narrower than the table of the document was measured
// only for columns that keep their widths. For columns that stay too wide,
// Apple's ibtool makes the table wider and shows the horizontal scroller, which
// is refused.
uint32_t readColumnFit(document::Reader &reader,
                       std::vector<ColumnNote> &columns,
                       const ColumnRoom &table, int64_t style,
                       int64_t highlight, int64_t columnStyle, bool resizing) {
  if (columns.empty()) {
    reader.refuseElement("without a column is not supported");
    return 0;
  }
  const auto refuse = [&reader]() {
    reader.refuseElement("whose columns Apple's ibtool would resize is not "
                         "supported");
    return 0u;
  };
  const double spacing = table.spacing;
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
  const bool stretched =
      !resizing && columnStyle == UniformStyle && columns.size() > 1;
  // Where the document gives the table and its content view different widths,
  // only columns that need less than both were measured.
  if (table.shown != table.before) {
    const double needed = sum() + room;
    return !stretched && needed <= table.before && needed < table.shown &&
                   needed < table.width
               ? 1
               : refuse();
  }
  const double excess = sum() + room - table.before;
  const bool shrinks = table.width < table.before;
  if (stretched || excess == 0 || (automatic && excess == room - spacing)) {
    // Nothing changes in the usual case.
    if (excess == 0 && table.width == table.before && !automatic)
      return 2;
    if (shrinks || columnStyle != UniformStyle)
      return refuse();
    const bool fits = stretched
                          ? widenColumns(columns, -excess)
                          : narrowColumns(columns, columnStyle, excess) &&
                                isWithinLimits(columns);
    const double last = automatic && table.bordered ? StyleRoom : room;
    if (!fits || !widenColumns(columns, table.width - last - sum()))
      return refuse();
    return 2;
  }
  if (excess < 0)
    return table.width == table.before ||
                   sum() + room < std::min(table.width, table.before)
               ? 1
               : refuse();
  // The columns need the plain style to fit and another style not to.
  if (sum() + spacing > table.before ||
      !narrowColumns(columns, columnStyle, room - spacing))
    return refuse();
  const double needed = sum() + room;
  if (needed > table.before || (automatic && needed == table.before))
    return refuse();
  if (table.width == table.before)
    return needed == table.width ? 2 : 1;
  // Only with columns that the user can resize.
  if (!resizing)
    return refuse();
  if (needed != table.before && needed < table.width)
    return 1;
  // The columns are fitted a second time: none may be at a limit in between.
  if (!isWithinLimits(columns))
    return refuse();
  const double last = automatic && table.bordered ? StyleRoom : room;
  const double wider = table.width - last - sum();
  // For columns that stayed too wide, Apple's ibtool splits an uneven amount,
  // and any amount among more than two columns, otherwise than above.
  size_t followers = 0;
  for (const ColumnNote &column : columns)
    followers += (column.resizing & FollowsTable) != 0;
  if (needed != table.before && columnStyle == UniformStyle &&
      followers > 1 && (followers > 2 || std::fmod(wider, 2) != 0))
    return refuse();
  return fitColumns(columns, columnStyle, wider) ? 2 : refuse();
}

} // namespace appkit
