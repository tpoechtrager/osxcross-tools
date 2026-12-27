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

#ifndef OSXCROSS_COMMON_CRYPTO_IDENTITY_PURPOSE_H
#define OSXCROSS_COMMON_CRYPTO_IDENTITY_PURPOSE_H

// What a certificate of a developer may be used for, by its extensions.

#include "common/crypto/x509/x509.h"

namespace identity {

// For LookupPolicy::isEligible: the extended key usage codeSigning and the
// key usage digitalSignature. Apple's codesign on macOS 26 finds no identity
// without them.
bool isCodeSigningCertificate(const x509::Certificate &leaf);

// The kinds of certificates that sign apps, by the markers of Apple's WWDR
// and Developer ID CPS (1.2.840.113635.100.6.1.*).
enum Purpose {
  DEVELOPMENT,  // iOS Development (.2) and Mac Development (.12)
  DISTRIBUTION, // iOS Distribution (.4) and Mac App Distribution (.7)
  DEVELOPER_ID  // Developer ID Application (.13)
};

// Whether the certificate is of the purpose for macOS or for the other
// platforms. A certificate without any of these markers, such as a
// self-signed one, has no purpose of its own and fits every one.
bool hasPurpose(const x509::Certificate &leaf, Purpose purpose, bool macOS);

} // namespace identity

#endif // OSXCROSS_COMMON_CRYPTO_IDENTITY_PURPOSE_H
