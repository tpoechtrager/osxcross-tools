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

#ifndef OSXCROSS_IBTOOL_UIKIT_RUNTIME_ATTRIBUTES_H
#define OSXCROSS_IBTOOL_UIKIT_RUNTIME_ATTRIBUTES_H

// The <userDefinedRuntimeAttributes> of views.

#include <vector>

#include "nib/builder.h"

namespace uikit {

// The UINibKeyValuePairsKey of a XIB. 'listed' is its UINibObjectsKey.
resources::Object *
makeKeyValuePairs(const std::vector<resources::Object *> &listed,
                  nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_RUNTIME_ATTRIBUTES_H
