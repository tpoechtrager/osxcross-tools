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


#ifndef OSXCROSS_IBTOOL_UIKIT_CELLS_H
#define OSXCROSS_IBTOOL_UIKIT_CELLS_H

#include "nib/builder.h"

namespace uikit {

// The fill functions of <tableViewCell> and of the content views with an id.
// Objects that Apple's ibtool generates, such as the separator and the
// constraints of a collection view cell, are in the views of a cell, but not in
// UINibObjectsKey: that lists what the notes refer to (walk.h).
void fillTableViewCell(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder);
void fillContentView(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder);

// The fill function of the <view key="contentView"> without an id of a
// <collectionViewCell>, whose cell has its constraints.
void fillAnonymousContentView(document::Reader &reader,
                              resources::Object &object,
                              nib::Builder &builder);

// The fill functions of <collectionViewCell> and of its
// <collectionViewCellContentView>, and of <collectionReusableView>.
void fillCollectionViewCell(document::Reader &reader,
                            resources::Object &object, nib::Builder &builder);
void fillReusableView(document::Reader &reader, resources::Object &object,
                      nib::Builder &builder);

// 'node' itself, or the content view of a collection view cell that has no id:
// the constraints and the safe area of such a cell are those of that view.
const document::Node &getConstrainedView(const document::Node &node);

// 0 for the view that 'cell', a <tableViewCell>, names as its detailTextLabel,
// 1 for its textLabel and 2 for another view.
size_t getLabelRank(const document::Node &cell, const document::Node &view,
                    nib::Builder &builder);

// Whether 'node' is a label that a <tableViewCell> names as its textLabel or
// detailTextLabel. It is a UITableViewLabel.
bool isCellLabel(const document::Node &node, nib::Builder &builder);

// Whether 'node' is the content view of a cell, which has its cell around it.
bool isContentView(const document::Node &node);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CELLS_H
