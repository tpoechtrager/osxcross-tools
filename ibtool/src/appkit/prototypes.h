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

#ifndef OSXCROSS_IBTOOL_APPKIT_PROTOTYPES_H
#define OSXCROSS_IBTOOL_APPKIT_PROTOTYPES_H

// The prototype views of view based tables: their frames in the columns.

#include <vector>

#include "appkit/reusable-views.h"
#include "appkit/tables.h"

namespace appkit {

// What the table says about the place of its columns.
struct ColumnLayout {
  const std::vector<ColumnNote> &columns;
  double spacingWidth, spacingHeight;
  int64_t style; // NSTableViewStyle
};

// Places and checks the prototypes of the columns of 'table'. Empty for a
// table without any.
std::vector<ReusableView> placePrototypes(const document::Node &table,
                                          const ColumnLayout &layout,
                                          nib::Builder &builder);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_PROTOTYPES_H
