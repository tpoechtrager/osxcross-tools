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

#ifndef OSXCROSS_IBTOOL_UIKIT_CONNECTIONS_H
#define OSXCROSS_IBTOOL_UIKIT_CONNECTIONS_H

// The <connections> of a XIB: outlets, outlet collections and actions.

#include "nib/builder.h"

namespace uikit {

// The UINibConnectionsKey of the objects that 'builder' has compiled.
resources::Object *makeConnections(nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONNECTIONS_H
