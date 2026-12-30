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
 *  exception for OpenSSL; see stapler/COPYING.                        *
 ***********************************************************************/

#ifndef OSXCROSS_STAPLER_ITEM_BUNDLE_H
#define OSXCROSS_STAPLER_ITEM_BUNDLE_H

// Bundles with a directory Contents/ (apps, plug-ins, kernel extensions) and
// a signed Mach-O file as their main executable. The ticket is the file
// Contents/CodeResources; _CodeSignature/CodeResources is something else.

#include <memory>
#include <string>

#include "item/item.h"

namespace item {

// Only the layout is read: nothing below 'path' is followed if it is a
// symbolic link, and neither is 'path' itself.
std::unique_ptr<Item> openBundle(const std::string &path, bool forWriting,
                                 Error &error);

} // namespace item

#endif // OSXCROSS_STAPLER_ITEM_BUNDLE_H
