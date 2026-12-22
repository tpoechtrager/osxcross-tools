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

#include "common/crypto/kdf.h"

#include <initializer_list>

namespace crypto {

namespace {

Bytes digest(Hasher &hasher) {
  Bytes result(getDigestSize(hasher.getAlgorithm()));
  hasher.finish(result.data());
  return result;
}

} // unnamed namespace

Bytes hmac(const Backend &backend, HashAlgorithm algorithm, const Bytes &key,
           const Bytes &data) {
  return hmac(backend, algorithm, key, data.data(), data.size(), nullptr, 0);
}

Bytes hmac(const Backend &backend, HashAlgorithm algorithm, const Bytes &key,
           const void *data, size_t size, const void *tail, size_t tailSize) {
  std::unique_ptr<Hasher> hasher = backend.createHasher(algorithm);

  if (!hasher)
    return Bytes();

  const size_t blockSize = getHashBlockSize(algorithm);
  Bytes block = key;

  if (block.size() > blockSize) {
    hasher->update(key.data(), key.size());
    block = digest(*hasher);
  }

  block.resize(blockSize);
  Bytes pad(blockSize);

  for (size_t i = 0; i < blockSize; ++i)
    pad[i] = static_cast<uint8_t>(block[i] ^ 0x36);

  hasher->update(pad.data(), pad.size());
  hasher->update(data, size);

  if (tailSize != 0)
    hasher->update(tail, tailSize);

  const Bytes inner = digest(*hasher);

  for (size_t i = 0; i < blockSize; ++i)
    pad[i] = static_cast<uint8_t>(block[i] ^ 0x5c);

  hasher->update(pad.data(), pad.size());
  hasher->update(inner.data(), inner.size());
  return digest(*hasher);
}

Bytes pbkdf2(const Backend &backend, HashAlgorithm algorithm,
             const Bytes &password, const Bytes &salt, uint32_t iterations,
             size_t size) {
  Bytes result;

  for (uint32_t block = 1; result.size() < size; ++block) {
    Bytes u = salt;
    u.push_back(static_cast<uint8_t>(block >> 24));
    u.push_back(static_cast<uint8_t>(block >> 16));
    u.push_back(static_cast<uint8_t>(block >> 8));
    u.push_back(static_cast<uint8_t>(block));
    u = hmac(backend, algorithm, password, u);

    if (u.empty())
      return Bytes();

    Bytes t = u;

    for (uint32_t i = 1; i < iterations; ++i) {
      u = hmac(backend, algorithm, password, u);

      for (size_t j = 0; j < t.size(); ++j)
        t[j] ^= u[j];
    }

    result.insert(result.end(), t.begin(), t.end());
  }

  result.resize(size);
  return result;
}

Bytes derivePKCS12Key(const Backend &backend, HashAlgorithm algorithm,
                      const Bytes &password, const Bytes &salt,
                      uint32_t iterations, uint8_t purpose, size_t size) {
  std::unique_ptr<Hasher> hasher = backend.createHasher(algorithm);

  if (!hasher)
    return Bytes();

  // The names follow RFC 7292, B.2: v is the block size of the hash, D
  // the diversifier, I the salt and the password, each repeated to a
  // multiple of v bytes.
  const size_t v = getHashBlockSize(algorithm);
  const Bytes d(v, purpose);
  Bytes i;

  for (const Bytes *part : {&salt, &password}) {
    const size_t length = (part->size() + v - 1) / v * v;

    for (size_t k = 0; k < length; ++k)
      i.push_back((*part)[k % part->size()]);
  }

  Bytes result;

  for (;;) {
    hasher->update(d.data(), d.size());
    hasher->update(i.data(), i.size());
    Bytes a = digest(*hasher);

    for (uint32_t k = 1; k < iterations; ++k) {
      hasher->update(a.data(), a.size());
      a = digest(*hasher);
    }

    result.insert(result.end(), a.begin(), a.end());

    if (result.size() >= size)
      break;

    // I_j = (I_j + B + 1) mod 2^(8v) for each block I_j of I, where B is A
    // repeated to v bytes.
    Bytes b(v);

    for (size_t k = 0; k < v; ++k)
      b[k] = a[k % a.size()];

    for (size_t start = 0; start < i.size(); start += v) {
      unsigned carry = 1;

      for (size_t k = v; k-- > 0;) {
        carry += i[start + k] + b[k];
        i[start + k] = static_cast<uint8_t>(carry);
        carry >>= 8;
      }
    }
  }

  result.resize(size);
  return result;
}

} // namespace crypto
