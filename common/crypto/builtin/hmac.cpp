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

#include "common/crypto/builtin/hmac.h"

#include <algorithm>
#include <cassert>

namespace crypto {
namespace builtin {

Hmac::Hmac(HashAlgorithm algorithm, const uint8_t *key, size_t keySize)
    : hasher(getBackend().createHasher(algorithm)) {
  assert(hasher);

  // The block size of the hash (FIPS 180-4, 1).
  const size_t blockSize = algorithm == SHA384 ? 128 : 64;
  Bytes block(blockSize, 0);

  if (keySize > blockSize) {
    hasher->update(key, keySize);
    hasher->finish(block.data());
  } else if (keySize) {
    std::copy(key, key + keySize, block.begin());
  }

  Bytes innerKey(blockSize);
  outerKey.resize(blockSize);

  for (size_t i = 0; i < blockSize; ++i) {
    innerKey[i] = block[i] ^ 0x36;
    outerKey[i] = block[i] ^ 0x5c;
  }

  hasher->update(innerKey.data(), innerKey.size());
}

void Hmac::update(const uint8_t *data, size_t size) {
  hasher->update(data, size);
}

Bytes Hmac::finish() {
  Bytes inner(getDigestSize(hasher->getAlgorithm()));
  hasher->finish(inner.data());

  hasher->update(outerKey.data(), outerKey.size());
  hasher->update(inner.data(), inner.size());

  Bytes mac(inner.size());
  hasher->finish(mac.data());
  return mac;
}

} // namespace builtin
} // namespace crypto
