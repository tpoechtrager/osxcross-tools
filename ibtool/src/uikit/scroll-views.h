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

#ifndef OSXCROSS_IBTOOL_UIKIT_SCROLL_VIEWS_H
#define OSXCROSS_IBTOOL_UIKIT_SCROLL_VIEWS_H

// UIScrollView.

#include "nib/builder.h"

namespace uikit {

// The properties of a scroll view, which its subclasses have, too. A table view
// does not write whether it shows the vertical indicator.
void setScrolling(document::Reader &reader, resources::Object &view,
                  bool writesVerticalIndicator = true);

// The fill function of <scrollView>.
void fillScrollView(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_SCROLL_VIEWS_H
