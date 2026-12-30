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

#ifndef OSXCROSS_IBTOOL_UIKIT_GUIDES_H
#define OSXCROSS_IBTOOL_UIKIT_GUIDES_H

#include <vector>

#include "nib/builder.h"

namespace uikit {

// Gives 'guide', the safe area of 'view', its values.
void fillSafeArea(resources::Object &guide, resources::Object &view,
                  nib::Builder &builder);

// The fill function of <viewLayoutGuide>.
void fillSafeAreaGuide(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder);

// The guide without a view that a view with a safe area has among its
// objects.
resources::Object *makeEmptyGuide(nib::Builder &builder);

// The top and bottom layout guides of the view of a controller, which a
// document without safe areas has. Their constraints to the view are appended
// to 'constraints'.
std::vector<resources::Object *>
makeSupportGuides(resources::Object &view, resources::Object &constraints,
                  nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_GUIDES_H
