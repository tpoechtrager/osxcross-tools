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

#ifndef OSXCROSS_IBTOOL_UIKIT_VIEWS_H
#define OSXCROSS_IBTOOL_UIKIT_VIEWS_H

// What all views have, and UIView.

#include "nib/builder.h"

namespace uikit {

// What the view of a controller puts into its NIB besides itself, by the names
// for nib::Builder::getNamed(). Both lists are made before the view is
// compiled.
extern const char *const ObjectsName;       // UINibObjectsKey
extern const char *const TraitStoragesName; // UINibTraitStorageListsKey

// Gives 'view' its place, as the table of frames has it, and the values that
// every view of a document has. False, with a problem, without a frame.
bool setViewValues(document::Reader &reader, resources::Object &view,
                   nib::Builder &builder);

resources::Object *makeList(nib::Builder &builder,
                            const std::vector<resources::Object *> &items);

// The fill function of <view>.
void fillView(document::Reader &reader, resources::Object &object,
              nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_VIEWS_H
