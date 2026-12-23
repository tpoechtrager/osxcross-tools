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

#ifndef OSXCROSS_COMMON_CRYPTO_IDENTITY_APPLE_CERTIFICATES_H
#define OSXCROSS_COMMON_CRYPTO_IDENTITY_APPLE_CERTIFICATES_H

// Apple's certificates that are built into the programs from the lists of
// formats/third_party/apple-roots, to complete the chain of a signing
// identity. The build checked each against the SHA-256 pinned there;
// nothing is read at run time.

#include <vector>

#include "common/base/util/bytes.h"

namespace identity {

// The intermediates that issue developers' certificates, in DER.
std::vector<util::Bytes> getAppleIntermediates();

// The roots above them.
std::vector<util::Bytes> getAppleRoots();

} // namespace identity

#endif // OSXCROSS_COMMON_CRYPTO_IDENTITY_APPLE_CERTIFICATES_H
