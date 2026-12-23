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

#include "common/crypto/builtin/backend.h"

#include "common/crypto/builtin/sha.h"

namespace crypto {
namespace builtin {

namespace {

template <typename Hash, HashAlgorithm algorithm>
class BuiltinHasher : public Hasher {
public:
  HashAlgorithm getAlgorithm() const override { return algorithm; }

  void update(const void *data, size_t size) override {
    if (size)
      hash.update(static_cast<const uint8_t *>(data), size);
  }

  void finish(uint8_t *digest) override {
    hash.finish(digest);
    hash.reset();
  }

private:
  Hash hash;
};

} // unnamed namespace

const char *BuiltinBackend::getName() const { return "builtin"; }

std::unique_ptr<Hasher> BuiltinBackend::createHasher(
    HashAlgorithm algorithm) const {
  switch (algorithm) {
  case SHA1:
    return std::unique_ptr<Hasher>(new BuiltinHasher<Sha1, SHA1>);
  case SHA256:
    return std::unique_ptr<Hasher>(new BuiltinHasher<Sha256, SHA256>);
  case SHA384:
    return std::unique_ptr<Hasher>(new BuiltinHasher<Sha384, SHA384>);
  case SHA512:
    return std::unique_ptr<Hasher>(new BuiltinHasher<Sha512, SHA512>);
  case UNKNOWN_HASH_ALGORITHM:
    break;
  }

  return std::unique_ptr<Hasher>();
}

bool checkDigest(HashAlgorithm algorithm, size_t digestSize,
                 std::string &error) {
  if (!getDigestSize(algorithm)) {
    error = "unsupported hash algorithm";
    return false;
  }

  if (digestSize != getDigestSize(algorithm)) {
    error = "the digest has " + std::to_string(digestSize) +
            " bytes, but " + getHashAlgorithmName(algorithm) + " has " +
            std::to_string(getDigestSize(algorithm));
    return false;
  }

  return true;
}

const Backend &getBackend() {
  static const BuiltinBackend Instance;
  return Instance;
}

} // namespace builtin
} // namespace crypto
