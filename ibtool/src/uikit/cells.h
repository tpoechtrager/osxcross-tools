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

// The fill functions of <tableViewCell> and of its content view. Objects that
// Apple's ibtool generates, such as the separator, are in the views of a cell,
// but not in UINibObjectsKey: that lists what the notes refer to (walk.h).
void fillTableViewCell(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder);
void fillContentView(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder);

// Whether 'node' is the content view of a cell, which has its cell around it.
bool isContentView(const document::Node &node);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CELLS_H
