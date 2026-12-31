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

#ifndef OSXCROSS_IBTOOL_APPKIT_CONSTRAINT_ORDER_H
#define OSXCROSS_IBTOOL_APPKIT_CONSTRAINT_ORDER_H

// The order of the constraints of a view in the archive.

#include <string>
#include <vector>

#include "appkit/constraints.h"

namespace appkit {

// The elements whose subviews the constraints of the views around them can be
// about.
bool holdsViews(const std::string &name);

// The views from 'view' down to 'item', without 'view'; false if 'item' is not
// inside of 'view' through the subviews of the elements of holdsViews(): views,
// custom views, stack views and visual effect views. The content view of a box
// stands for the box.
bool getPath(const document::Node &view, const document::Node &item,
             std::vector<const document::Node *> &path);

// -1 or 1 for the order of two constraints of 'view', 0 if it is not known.
int compareConstraints(const Entry &a, const Entry &b,
                       const document::Node &view, const nib::Frames &frames);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_CONSTRAINT_ORDER_H
