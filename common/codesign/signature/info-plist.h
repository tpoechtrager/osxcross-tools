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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_CODESIGN_SIGNATURE_INFO_PLIST_H
#define OSXCROSS_COMMON_CODESIGN_SIGNATURE_INFO_PLIST_H

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"

namespace signature {

// Reads the Info.plist of a __TEXT,__info_plist section. As Apple's
// codesign on macOS 26, it ignores what follows the first "</plist>":
// codesign_allocate of Xcode 27.3 has two copies of its Info.plist there.
bool parseInfoPlistSection(const util::Bytes &section, plist::Value &value);

} // namespace signature

#endif // OSXCROSS_COMMON_CODESIGN_SIGNATURE_INFO_PLIST_H
