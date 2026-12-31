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

#ifndef OSXCROSS_IBTOOL_UIKIT_BUTTONS_H
#define OSXCROSS_IBTOOL_UIKIT_BUTTONS_H

// Buttons without a configuration.

#include "nib/builder.h"

namespace uikit {

// The size of the font of a button that names none, which depends on whether
// it is a system button.
int getButtonFontSize(bool system);

void fillButton(document::Reader &reader, resources::Object &object,
                nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_BUTTONS_H
