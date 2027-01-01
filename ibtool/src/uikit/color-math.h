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

#ifndef OSXCROSS_IBTOOL_UIKIT_COLOR_MATH_H
#define OSXCROSS_IBTOOL_UIKIT_COLOR_MATH_H

// The conversions of colors that ibtool of macOS makes. They are ported from
// paron (MIT, see ../../COPYING.third-party), which fitted them to what macOS
// returns. The order of the operations matters to the last bit.

namespace uikit {

// A calibrated gray as the gray with a gamma of 2.2 of sRGB.
float convertCalibratedWhite(float white);

// Calibrated (generic) RGB as extended sRGB, by way of Display P3.
void convertCalibratedRgb(const float (&rgb)[3], float (&srgb)[3]);

// Device RGB of a view, as extended sRGB.
void convertDeviceRgb(const float (&rgb)[3], float (&srgb)[3]);

// Display P3 as extended sRGB.
void convertP3(const float (&p3)[3], float (&srgb)[3]);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_COLOR_MATH_H
