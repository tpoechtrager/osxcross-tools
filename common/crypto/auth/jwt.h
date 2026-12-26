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

#ifndef OSXCROSS_COMMON_CRYPTO_AUTH_JWT_H
#define OSXCROSS_COMMON_CRYPTO_AUTH_JWT_H

// JSON Web Tokens (RFC 7519) that a client signs to log in to a service.

#include <string>

#include "common/base/plist/plist.h"
#include "common/crypto/crypto.h"

namespace auth {

// Makes a token with the claims, a dictionary, in the compact form of RFC
// 7515, signed with ES256 (RFC 7518, 3.4). The key must be one of P-256.
// 'keyID' tells the service which key it is (the header "kid").
bool makeJWT(const crypto::ECPrivateKey &key, const std::string &keyID,
             const plist::Value &claims, std::string &token,
             std::string &error);

} // namespace auth

#endif // OSXCROSS_COMMON_CRYPTO_AUTH_JWT_H
