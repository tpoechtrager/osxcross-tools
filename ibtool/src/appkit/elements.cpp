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

#include "appkit/elements.h"

namespace appkit {

const nib::Element Elements[] = {
    {"application", "NSCustomObject", createApplication, fillApplication},
    {"customObject", "NSCustomObject", createCustomObject, nullptr},
    {"menu", "NSMenu", nib::makePlain, fillMenu},
    {"menuItem", "NSMenuItem", createMenuItem, fillMenuItem},
    {"userDefaultsController", "NSUserDefaultsController",
     createUserDefaultsController, nullptr},
};

const size_t ElementCount = sizeof(Elements) / sizeof(*Elements);

} // namespace appkit
