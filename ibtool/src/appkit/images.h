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

#ifndef OSXCROSS_IBTOOL_APPKIT_IMAGES_H
#define OSXCROSS_IBTOOL_APPKIT_IMAGES_H

// Images that the NIB names, and image views.

#include <string>

#include "nib/builder.h"

namespace appkit {

// The image of that name, one object for each in a NIB: one of the system, or
// one of the <resources> of the document. 'symbol' is one of the system's
// symbols. Null, with a problem, for others.
resources::Object *makeImage(document::Reader &reader, const std::string &name,
                             nib::Builder &builder, bool symbol = false);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_IMAGES_H
