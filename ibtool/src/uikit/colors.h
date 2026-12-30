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

#ifndef OSXCROSS_IBTOOL_UIKIT_COLORS_H
#define OSXCROSS_IBTOOL_UIKIT_COLORS_H

#include "nib/builder.h"

namespace uikit {

// The UIColor of a <color> element; null if it is refused. A named color is
// taken from the resources of the document.
resources::Object *makeColor(const document::Node &color,
                             nib::Builder &builder);

// The name of a named color; empty for other colors.
std::string getColorName(const document::Node &color);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_COLORS_H
