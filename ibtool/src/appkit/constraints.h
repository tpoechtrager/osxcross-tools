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

#ifndef OSXCROSS_IBTOOL_APPKIT_CONSTRAINTS_H
#define OSXCROSS_IBTOOL_APPKIT_CONSTRAINTS_H

// The constraints of macOS views: which are supported and their order in the
// archive.

#include <map>
#include <vector>

#include "nib/builder.h"

namespace appkit {

// The constraints of a view, in the order of the archive, by the position of
// the view in the document.
typedef std::map<size_t, std::vector<const document::Node *>> ViewConstraints;

// Tells the builder which views the constraints at 'node' and below are about.
// Before the views are compiled.
void findConstrainedViews(const document::Node &node, nib::Builder &builder);

// Compiles the constraints of the views at 'node' and below, after the views
// themselves.
void makeConstraints(const document::Node &node, nib::Builder &builder,
                     ViewConstraints &constraints);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_CONSTRAINTS_H
