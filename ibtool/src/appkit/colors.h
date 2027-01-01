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

#ifndef OSXCROSS_IBTOOL_APPKIT_COLORS_H
#define OSXCROSS_IBTOOL_APPKIT_COLORS_H

// NSColor.

#include <string>

#include "nib/builder.h"

namespace appkit {

// The NSColorSpace of generic RGB, one for all colors of a NIB.
resources::Object *makeRgbSpace(nib::Builder &builder);

// The name of the <color> with this key of a color of the catalog "System";
// "" without the element. Other colors are a problem.
std::string readColorName(document::Reader &reader, const char *key,
                          nib::Builder &builder);

// The color of that name, one object for each name in a NIB. A name whose
// components are not known is a problem, at 'reader'.
resources::Object *makeSystemColor(document::Reader &reader,
                                   const std::string &name,
                                   nib::Builder &builder);

// Whether the <color> 'node' is this calibrated gray, without transparency.
bool isCalibratedGray(const document::Node &node, double white,
                      nib::Builder &builder);

// The color of the <color> with this key: one of the catalog "System", a
// calibrated or device color, or black or white of sRGB or generic gray.
// Equal ones are one object or several, as Apple's
// ibtool does it. Null without the element, and with a problem for a color
// that is not supported.
resources::Object *readColor(document::Reader &reader, const char *key,
                             nib::Builder &builder);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_COLORS_H
