/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


// References to settings in property lists.

#ifndef OSXCROSS_XC_PROJECT_BUILD_SETTINGS_PLIST_H
#define OSXCROSS_XC_PROJECT_BUILD_SETTINGS_PLIST_H

#include "common/base/plist/plist.h"
#include "settings/table.h"

namespace settings {

// Expands the references in all strings of a property list, with expandKeys
// also in the keys of the dictionaries.
void expandPropertyList(plist::Value &value, const Table &table,
                        bool expandKeys);

} // namespace settings

#endif // OSXCROSS_XC_PROJECT_BUILD_SETTINGS_PLIST_H
