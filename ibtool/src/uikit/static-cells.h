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

#ifndef OSXCROSS_IBTOOL_UIKIT_STATIC_CELLS_H
#define OSXCROSS_IBTOOL_UIKIT_STATIC_CELLS_H

// The static cells of a table view: the sections that the document has become
// a UITableViewDataSource at the top of the NIB of the view.

#include <vector>

#include "nib/builder.h"
#include "uikit/storyboard.h"

namespace uikit {

// builder.getNamed() of it is the data source, if the NIB has one.
extern const char *const StaticDataSourceName;

// Whether 'view' is a <tableView> with static cells.
bool hasStaticCells(const document::Node &view);

// The <tableViewCell>s of each section of 'view', which has static cells.
std::vector<std::vector<const document::Node *>>
getStaticCells(const document::Node &view);

// Compiles the <sections> of 'view', which has static cells. 'reader' reads
// it.
void compileStaticSections(document::Reader &reader, nib::Builder &builder);

// The fill functions of <sections> and <tableViewSection>.
void fillStaticSections(document::Reader &reader, resources::Object &object,
                        nib::Builder &builder);
void fillStaticSection(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder);

// Where the outlet collections of a view with static cells go in the list is
// not known.
void checkStaticCollections(const Archive &archive,
                            document::Problems &problems);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_STATIC_CELLS_H
