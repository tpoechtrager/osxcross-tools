/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_CODESIGN_SIGNATURE_ENTITLEMENTS_H
#define OSXCROSS_CODESIGN_SIGNATURE_ENTITLEMENTS_H

// Entitlements: a property list with a dictionary at the top. The signature
// has it twice, as XML (slot 5) and in Apple's DER form (slot 7), which iOS
// 15 and macOS 12 and later read.

#include <string>

#include "common/plist/plist.h"
#include "common/util/bytes.h"

namespace signature {

// The DER form of entitlements, without the blob header:
//
//   [APPLICATION 16] { INTEGER 1, dictionary }
//   dictionary = [CONTEXT 16] { SEQUENCE { UTF8String key, value } ... }
//
// with the members sorted by the bytes of their keys, arrays as SEQUENCE,
// booleans, integers and UTF8Strings. Other types (real, date, data) cannot
// be encoded, as with Apple's codesign. Fails if the property list cannot be
// read, has no dictionary at the top or a type that cannot be encoded.
bool encodeEntitlements(const std::string &plist, util::Bytes &der,
                        std::string &error);

// Constraints use the same DER dictionary format but also allow data.
bool encodeDictionaryDER(const plist::Value &root, bool allowData,
                         util::Bytes &der, std::string &error);

// The value of DER entitlements, for codesign -d --entitlements.
bool decodeEntitlements(const util::Bytes &der, plist::Value &value,
                        std::string &error);

// The flags of the executable segment (ExecSeg*) that entitlements ask
// for, as Apple's codesign sets them: get-task-allow and run-unsigned-code
// allow unsigned pages, and the private entitlements of debuggers, JIT,
// library validation and blessed CDHashes have flags of their own. Only
// the boolean value true counts. 'plist' is the XML or binary property
// list; 0 if it cannot be read.
uint64_t getExecSegFlags(const std::string &plist);

} // namespace signature

#endif // OSXCROSS_CODESIGN_SIGNATURE_ENTITLEMENTS_H
