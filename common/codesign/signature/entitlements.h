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

#ifndef OSXCROSS_COMMON_CODESIGN_SIGNATURE_ENTITLEMENTS_H
#define OSXCROSS_COMMON_CODESIGN_SIGNATURE_ENTITLEMENTS_H

// Entitlements: a property list with a dictionary at the top. The signature
// has it twice, as XML (slot 5) and in Apple's DER form (slot 7), which iOS
// 15 and macOS 12 and later read.

#include <string>

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"

namespace signature {

// The DER form of entitlements, without the blob header:
//
//   [APPLICATION 16] { INTEGER 1, dictionary }
//   dictionary = [CONTEXT 16] { SEQUENCE { UTF8String key, value } ... }
//
// with the members sorted by the bytes of their keys, arrays as SEQUENCE,
// booleans, integers and UTF8Strings. Other types (real, date, data) cannot
// be encoded, as with Apple's codesign. Fails if the property list cannot be
// read or is binary, has no dictionary at the top, a repeated or empty key,
// a type that cannot be encoded or values in more than 12 dictionaries and
// arrays, or if its XML has what Apple's codesign does not read, such as
// CDATA sections or CR between elements. 'preserved' accepts such XML: Apple's
// codesign on macOS 27 does if it comes from the old signature.
bool encodeEntitlements(const std::string &plist, util::Bytes &der,
                        std::string &error, bool preserved = false);

// Constraints use the same DER dictionary format but also allow data.
bool encodeDictionaryDER(const plist::Value &root, bool allowData,
                         util::Bytes &der, std::string &error);

// The value of DER entitlements, for codesign -d --entitlements.
bool decodeEntitlements(const util::Bytes &der, plist::Value &value,
                        std::string &error);

} // namespace signature

#endif // OSXCROSS_COMMON_CODESIGN_SIGNATURE_ENTITLEMENTS_H
