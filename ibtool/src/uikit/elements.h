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

#ifndef OSXCROSS_IBTOOL_UIKIT_ELEMENTS_H
#define OSXCROSS_IBTOOL_UIKIT_ELEMENTS_H

#include "nib/builder.h"

namespace uikit {

extern const nib::Element Elements[];
extern const size_t ElementCount;

// What the view of a controller puts into its NIB besides itself, by the names
// for nib::Builder::getNamed(). Both lists are made before the view is
// compiled.
extern const char *const ObjectsName;       // UINibObjectsKey
extern const char *const TraitStoragesName; // UINibTraitStorageListsKey

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_ELEMENTS_H
