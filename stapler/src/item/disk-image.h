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

#ifndef OSXCROSS_STAPLER_ITEM_DISK_IMAGE_H
#define OSXCROSS_STAPLER_ITEM_DISK_IMAGE_H

// Disk images in the UDIF format. The ticket is an entry of the signature
// (common/codesign/dmg/image.h).

#include <memory>
#include <string>

#include "item/item.h"

namespace item {

// Whether the file ends like a disk image.
bool isDiskImage(const std::string &path);

std::unique_ptr<Item> openDiskImage(const std::string &path, bool forWriting,
                                    Error &error);

} // namespace item

#endif // OSXCROSS_STAPLER_ITEM_DISK_IMAGE_H
