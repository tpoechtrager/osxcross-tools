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

#ifndef OSXCROSS_IBTOOL_UIKIT_BARS_H
#define OSXCROSS_IBTOOL_UIKIT_BARS_H

#include "nib/builder.h"

namespace uikit {

// The fill function of <navigationBar> and <tabBar>. Apple's ibtool takes only
// the place of the frame of the document.
void fillBar(document::Reader &reader, resources::Object &object,
             nib::Builder &builder);

// The fill function of the <toolbar> of a navigation controller, whose items
// are those of the controllers that it shows.
void fillToolbar(document::Reader &reader, resources::Object &object,
                 nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_BARS_H
