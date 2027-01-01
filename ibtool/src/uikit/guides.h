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

#include <string>
#include <vector>

#include "nib/builder.h"
#include "shared/constraints.h"

namespace uikit {

// An equality of one attribute of two items, the second one of which may be
// none.
shared::Constraint makeEqual(resources::Object &first,
                             resources::Object *second,
                             shared::Attribute attribute);

// The object of class 'className' for a constraint that ibtool generates.
resources::Object *makeConstraintObject(const shared::Constraint &constraint,
                                        bool archived, const char *className,
                                        nib::Builder &builder);

// Gives 'guide', the safe area of 'view', its values.
void fillSafeArea(resources::Object &guide, resources::Object &view,
                  nib::Builder &builder);

// The create and fill functions of <viewLayoutGuide>: the safe area of a view
// or a guide of a scroll view.
resources::Object *makeGuideObject(document::Reader &reader,
                                   const nib::Element &element,
                                   nib::Builder &builder);
void fillLayoutGuide(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder);

// The guide without a view that a view with a safe area has among its
// objects.
resources::Object *makeEmptyGuide(nib::Builder &builder);

// builder.getNamed() of this is the object of 'guide', a
// <viewControllerLayoutGuide>.
std::string getGuideName(const document::Node &guide);

// The top and bottom layout guides of the view of a controller, which a
// document without safe areas has. Their constraints to the view are appended
// to 'constraints'.
std::vector<resources::Object *>
makeSupportGuides(resources::Object &view,
                  std::vector<resources::Object *> &constraints,
                  nib::Builder &builder);

// Lets the constraints find them by the <layoutGuides> of their controller.
void nameSupportGuides(const document::Node &controller,
                       const std::vector<resources::Object *> &guides,
                       nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_GUIDES_H
