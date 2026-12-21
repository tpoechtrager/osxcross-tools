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

#ifndef OSXCROSS_COMMON_CRYPTO_KDF_H
#define OSXCROSS_COMMON_CRYPTO_KDF_H

// HMAC and the key derivations of PKCS#12 files, built on the hashes of a
// backend, so that they are the same for every backend.

#include <cstdint>

#include "common/crypto/crypto.h"

namespace crypto {

// HMAC (RFC 2104).
Bytes hmac(const Backend &backend, HashAlgorithm algorithm, const Bytes &key,
           const Bytes &data);

// HMAC over two consecutive buffers without copying them.
Bytes hmac(const Backend &backend, HashAlgorithm algorithm, const Bytes &key,
           const void *data, size_t size, const void *tail, size_t tailSize);

// PBKDF2 (RFC 8018, 5.2) with HMAC of 'algorithm' as the pseudorandom
// function.
Bytes pbkdf2(const Backend &backend, HashAlgorithm algorithm,
             const Bytes &password, const Bytes &salt, uint32_t iterations,
             size_t size);

// The key derivation of PKCS#12 (RFC 7292, B.2). 'password' is the
// BMPString of the password with two zero bytes at the end, or empty.
// 'purpose' is 1 for a key, 2 for an initialization vector, 3 for a MAC
// key.
Bytes derivePKCS12Key(const Backend &backend, HashAlgorithm algorithm,
                      const Bytes &password, const Bytes &salt,
                      uint32_t iterations, uint8_t purpose, size_t size);

} // namespace crypto

#endif // OSXCROSS_COMMON_CRYPTO_KDF_H
