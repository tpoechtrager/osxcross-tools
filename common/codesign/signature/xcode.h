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

#ifndef OSXCROSS_COMMON_CODESIGN_SIGNATURE_XCODE_H
#define OSXCROSS_COMMON_CODESIGN_SIGNATURE_XCODE_H

#include <cstdint>
#include <string>

#include "common/base/util/bytes.h"

namespace signature {

struct XcodeSignatureResult {
  XcodeSignatureResult() : now(0), signerNotAfter(0), issuerNotAfter(0) {}

  std::string signer, issuer;
  int64_t now, signerNotAfter, issuerNotAfter; // seconds since 1970
  std::string version; // CFBundleShortVersionString of Xcode
};

// The SHA-256 of the DER of Apple Code Signing Certification Authority
// in Xcode 6.0.1, 6.4, 7 and 7.3.1. The CA has no Apple marker extension.
extern const char AppleCodeSigningCA[];

// Checks the CMS signature of the primary CodeDirectory of the first
// Mach-O slice, its chain through 'intermediate' (hex SHA-256) to 'root'
// (DER), Xcode's identity and the seals of Info.plist and CodeResources.
// 'now' is in seconds since 1970. Only the root must still be valid.
// Does not check executable pages or the resources listed in CodeResources.
// Sets 'result' on success and 'error' on failure.
bool verifyXcodeSignature(const util::Bytes &executable,
                          const util::Bytes &info,
                          const util::Bytes &resources,
                          const util::Bytes &root, int64_t now,
                          XcodeSignatureResult &result, std::string &error,
                          const std::string &intermediate = AppleCodeSigningCA);

} // namespace signature

#endif // OSXCROSS_COMMON_CODESIGN_SIGNATURE_XCODE_H
