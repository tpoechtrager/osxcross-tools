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

#ifndef OSXCROSS_IBTOOL_UIKIT_ACCESSIBILITY_H
#define OSXCROSS_IBTOOL_UIKIT_ACCESSIBILITY_H

// The <accessibility> of views.

#include "nib/builder.h"

namespace uikit {

// The UINibAccessibilityConfigurationsKey of a XIB, in the order of the
// document.
resources::Object *makeAccessibility(nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_ACCESSIBILITY_H
