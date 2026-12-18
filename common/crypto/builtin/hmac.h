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

#ifndef OSXCROSS_COMMON_CRYPTO_BUILTIN_HMAC_H
#define OSXCROSS_COMMON_CRYPTO_BUILTIN_HMAC_H

// HMAC after RFC 2104 and FIPS 198-1, with the builtin hashes.

#include "common/crypto/crypto.h"

namespace crypto {
namespace builtin {

class Hmac {
public:
  // 'algorithm' is SHA1, SHA256 or SHA384.
  Hmac(HashAlgorithm algorithm, const uint8_t *key, size_t keySize);

  void update(const uint8_t *data, size_t size);
  void update(const Bytes &data) { update(data.data(), data.size()); }
  // Returns the MAC. The object cannot be used afterwards.
  Bytes finish();

private:
  std::unique_ptr<Hasher> hasher;
  Bytes outerKey;
};

} // namespace builtin
} // namespace crypto

#endif // OSXCROSS_COMMON_CRYPTO_BUILTIN_HMAC_H
