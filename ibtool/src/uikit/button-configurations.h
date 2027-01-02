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

#ifndef OSXCROSS_IBTOOL_UIKIT_BUTTON_CONFIGURATIONS_H
#define OSXCROSS_IBTOOL_UIKIT_BUTTON_CONFIGURATIONS_H

// The <buttonConfiguration> of a button.

#include "nib/builder.h"

namespace uikit {

// The UIButtonConfiguration of 'node', the configuration of the button that
// 'button' reads. The title, font and states of such a button are not written,
// which this reads them for. Null, with a problem, if it is refused.
resources::Object *makeButtonConfiguration(document::Reader &button,
                                           const document::Node &node,
                                           nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_BUTTON_CONFIGURATIONS_H
