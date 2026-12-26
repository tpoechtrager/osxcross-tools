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

#ifndef OSXCROSS_COMMON_CODESIGN_DISTRIBUTION_ENTITLEMENTS_H
#define OSXCROSS_COMMON_CODESIGN_DISTRIBUTION_ENTITLEMENTS_H

// The entitlements of software for distribution.

#include <string>

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"

namespace distribution {

// Whether the XML entitlements of a signature (slot 5, without the header of
// the blob) have the form that Apple asks for: a complete XML property list
// with a dictionary, only ASCII characters, no byte order mark, and nothing
// after its end. Otherwise 'problem' says what is wrong.
bool checkEntitlementsFormat(const util::Bytes &xml, std::string &problem);

// Whether an entitlement is set: to true or to another way to write it, such
// as the string "YES" or the number 1.
bool isEntitlementSet(const plist::Value &entitlements, const char *name);

} // namespace distribution

#endif // OSXCROSS_COMMON_CODESIGN_DISTRIBUTION_ENTITLEMENTS_H
