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

#ifndef OSXCROSS_XC_PROJECT_BUILD_EXPORTING_SIGNED_ENTITLEMENTS_H
#define OSXCROSS_XC_PROJECT_BUILD_EXPORTING_SIGNED_ENTITLEMENTS_H

// The entitlements that the signatures of a Mach-O file have.

#include <string>

#include "common/base/plist/plist.h"

namespace exporting {

// Whether two values are the same; the order of the keys does not matter.
bool isSameValue(const plist::Value &a, const plist::Value &b);

enum SignatureState { UNSIGNED, SIGNED, PARTLY_SIGNED };

// Which architectures of a Mach-O file have a signature.
bool getSignatureState(const std::string &path, SignatureState &state,
                       std::string &error);

// Reads the entitlements of every architecture, both the XML and the DER
// representation. 'value' is an empty dictionary without any. Representations
// or architectures that differ are an error; a missing representation is not.
bool readSignedEntitlements(const std::string &path, plist::Value &value,
                            std::string &error);

} // namespace exporting

#endif // OSXCROSS_XC_PROJECT_BUILD_EXPORTING_SIGNED_ENTITLEMENTS_H
