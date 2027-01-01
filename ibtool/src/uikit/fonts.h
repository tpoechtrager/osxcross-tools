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

// The fonts of a document: those of the system and a few that are named.

#include <string>

#include "nib/builder.h"

namespace uikit {

struct Font {
  resources::Object *object; // the UIFont; null if the font is refused
  // The size in points to which a label counts a smallest size or factor,
  // also for a text style.
  double shrinkSize;
};

struct TextStyle {
  const char *name;
  // The sizes of the NIB are not those on the screen. A label counts its
  // smallest size from that at the usual content size.
  int size, shrinkSize;
  // That of a symbol beside a text of this style: 4 regular, 6 semibold.
  int symbolWeight;
};

// The text style of this name, or null.
const TextStyle *findTextStyle(const std::string &name);

// The font of the <fontDescription> child of 'reader' with this key, or the
// system font of 'missing' points without one.
Font makeFont(document::Reader &reader, const char *key, int missing,
              nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_FONTS_H
