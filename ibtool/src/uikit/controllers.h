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

#ifndef OSXCROSS_IBTOOL_UIKIT_CONTROLLERS_H
#define OSXCROSS_IBTOOL_UIKIT_CONTROLLERS_H

#include <string>

#include "document/head.h"
#include "nib/builder.h"

namespace uikit {

// The UIKit class of a controller element, which its NIB name begins with, or
// null for an element that is no controller. The reference of a storyboard is
// a view controller there.
const char *getControllerClass(const std::string &element);

// Whether the element is a controller with a view of its own in the document,
// which is compiled: a view, table view or collection view controller.
bool hasViewElement(const std::string &element);

// The name by which the builder of a NIB knows the table of external objects
// of a controller.
std::string getExternalObjectsName(const document::Node &controller);

// The name by which the builder of a NIB knows the list of the objects beside
// a controller, which the controller keeps. It has none without such objects.
std::string getKeptObjectsName(const document::Node &controller);

// The name of the NIB that has the view of a controller.
std::string getViewNibName(const document::Node &controller,
                           const document::Node &view);

// What stands for a controller of another storyboard.
void fillControllerReference(document::Reader &reader,
                             resources::Object &object, nib::Builder &builder);

// Reads what a view, navigation or tab bar controller in a scene can have
// beside what fillController() compiles, and refuses the rest of what it needs.
void checkController(const document::Node &node, const document::Head &head,
                     document::Problems &problems);

// The create and fill functions of <viewController>.
resources::Object *makeController(document::Reader &reader,
                                  const nib::Element &element,
                                  nib::Builder &builder);
void fillController(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONTROLLERS_H
