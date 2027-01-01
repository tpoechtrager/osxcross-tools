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

#ifndef OSXCROSS_IBTOOL_UIKIT_TABLE_VIEWS_H
#define OSXCROSS_IBTOOL_UIKIT_TABLE_VIEWS_H

// UITableView. Its prototypes have NIBs of their own (cell-archives.h) and its
// static cells are in static-cells.h.

#include "nib/builder.h"

namespace uikit {

// The fill function of the <refreshControl> of a table view controller.
void fillRefreshControl(document::Reader &reader, resources::Object &object,
                        nib::Builder &builder);

// The fill function of <tableView>.
void fillTableView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_TABLE_VIEWS_H
