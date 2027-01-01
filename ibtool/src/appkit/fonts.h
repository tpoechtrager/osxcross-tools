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

// NSfFlags of the default font of a cell, the system font of size 13; 0 for a
// cell without one.
const int ButtonFontFlags = 1044;
const int PopUpFontFlags = 1558;

// The system font of that name, size and NSfFlags, one object for equal fonts
// in a NIB.
resources::Object *makeSystemFont(const char *name, int size, int flags,
                                  nib::Builder &builder);

// The font of a table header, that of the text style "subheadline".
resources::Object *makeHeaderFont(nib::Builder &builder);

// The font of the <font> with this key of the element, one object for equal
// fonts in a NIB. 'standardFlags' are those of the cell's default font. Null,
// with a problem, for one that is not known or without the element.
// 'lineHeight' gets the height of a line, 0 if it was not measured.
resources::Object *readFont(document::Reader &reader, int standardFlags,
                            nib::Builder &builder, int *lineHeight = nullptr,
                            const char *key = "font");

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_FONTS_H
