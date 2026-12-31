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

#include "nib/builder.h"

namespace uikit {

// The name of the NIB that has the view of a controller.
std::string getViewNibName(const document::Node &controller,
                           const document::Node &view);

// The elements of the NIB of a controller: its view and everything below
// have their own.
nib::Part makeControllerPart(const document::Node &controller,
                             const document::Node &view);

// The create and fill functions of <viewController>.
resources::Object *makeController(document::Reader &reader,
                                  const nib::Element &element,
                                  nib::Builder &builder);
void fillController(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONTROLLERS_H
