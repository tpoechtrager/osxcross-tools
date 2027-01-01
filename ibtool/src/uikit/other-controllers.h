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

#ifndef OSXCROSS_IBTOOL_UIKIT_OTHER_CONTROLLERS_H
#define OSXCROSS_IBTOOL_UIKIT_OTHER_CONTROLLERS_H

// The fill functions of <avPlayerViewController> and <pageViewController>,
// whose view UIKit makes. A <hostingController> needs no more than
// fillController().

#include <string>

#include "nib/builder.h"

namespace uikit {

// A hosting, page or player controller.
bool isOtherController(const std::string &element);

void fillPlayerController(document::Reader &reader, resources::Object &object,
                          nib::Builder &builder);
void fillPageController(document::Reader &reader, resources::Object &object,
                        nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_OTHER_CONTROLLERS_H
