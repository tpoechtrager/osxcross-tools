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


#ifndef OSXCROSS_COMMON_CRYPTO_MD5_H
#define OSXCROSS_COMMON_CRYPTO_MD5_H

// MD5 (RFC 1321). Xcode derives the names of DerivedData directories from
// the MD5 of a path, and the old form of encrypted PEM keys derives its key
// with it; nothing here relies on it for security.

#include <string>

namespace crypto {

// The 16 bytes of the digest.
std::string md5(const std::string &data);

} // namespace crypto

#endif // OSXCROSS_COMMON_CRYPTO_MD5_H
