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

#ifndef OSXCROSS_IBTOOL_APPKIT_FONTS_H
#define OSXCROSS_IBTOOL_APPKIT_FONTS_H

// NSFont.

#include "nib/builder.h"

namespace appkit {

// The font of the <font key="font"> of the element, one object for equal
// fonts in a NIB. Null, with a problem, for one that is not known or without
// the element.
resources::Object *readFont(document::Reader &reader, nib::Builder &builder);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_FONTS_H
