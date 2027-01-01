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

#ifndef OSXCROSS_IBTOOL_UIKIT_FONTS_H
#define OSXCROSS_IBTOOL_UIKIT_FONTS_H

// The fonts of the system.

#include <string>

#include "nib/builder.h"

namespace uikit {

struct Font {
  resources::Object *object; // the UIFont; null if the font is refused
  // The size in points to which a label counts a smallest size or factor,
  // also for a text style.
  double shrinkSize;
};

// The font of the <fontDescription> child of 'reader' with this key, or the
// system font of 'missing' points without one.
Font makeFont(document::Reader &reader, const char *key, int missing,
              nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_FONTS_H
