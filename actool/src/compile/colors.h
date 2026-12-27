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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_ACTOOL_COMPILE_COLORS_H
#define OSXCROSS_ACTOOL_COMPILE_COLORS_H

#include "compile/context.h"

namespace compile {

// The color of an entry as actool stores it, with warnings where it reads a
// value in an unexpected way. Returns false for a color that is left out.
// 'appearance' is the number of the entry's appearance in the catalog.
bool makeColor(Context &context, const resources::CatalogSet &set,
               const resources::CatalogEntry &entry, uint16_t appearance,
               image::CarColor &color);

} // namespace compile

#endif // OSXCROSS_ACTOOL_COMPILE_COLORS_H
