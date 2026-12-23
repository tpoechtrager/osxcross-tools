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

#include "common/crypto/crypto.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <iostream>

#if !defined(OSXCROSS_TOOLS_CRYPTO_OPENSSL) && \
    !defined(OSXCROSS_TOOLS_CRYPTO_BUILTIN)
#error "no crypto backend is compiled in (see crypto.mk)"
#endif

#ifndef OSXCROSS_TOOLS_DEFAULT_CRYPTO
#error "OSXCROSS_TOOLS_DEFAULT_CRYPTO (the default backend) is not defined"
#endif

namespace crypto {

size_t getDigestSize(HashAlgorithm algorithm) {
  switch (algorithm) {
  case SHA1:
    return 20;
  case SHA256:
    return 32;
  case SHA384:
    return 48;
  case SHA512:
    return 64;
  case UNKNOWN_HASH_ALGORITHM:
    break;
  }

  return 0;
}

const char *getHashAlgorithmName(HashAlgorithm algorithm) {
  switch (algorithm) {
  case SHA1:
    return "sha1";
  case SHA256:
    return "sha256";
  case SHA384:
    return "sha384";
  case SHA512:
    return "sha512";
  case UNKNOWN_HASH_ALGORITHM:
    break;
  }

  return "unknown";
}

size_t getHashBlockSize(HashAlgorithm algorithm) {
  switch (algorithm) {
  case SHA1:
  case SHA256:
    return 64;
  case SHA384:
  case SHA512:
    return 128;
  case UNKNOWN_HASH_ALGORITHM:
    break;
  }

  return 0;
}

size_t getCurveFieldSize(Curve curve) {
  return curve == P256 ? 32 : curve == P384 ? 48 : 0;
}

size_t getBlockSize(BlockCipher cipher) {
  switch (cipher) {
  case AES:
    return 16;
  case TRIPLE_DES:
  case RC2:
    return 8;
  case UNKNOWN_BLOCK_CIPHER:
    break;
  }

  return 0;
}

namespace {

// The number of bits of an unsigned big-endian number.
size_t bitLength(const Bytes &value) {
  size_t i = 0;

  while (i < value.size() && value[i] == 0)
    ++i;

  if (i == value.size())
    return 0;

  size_t bits = (value.size() - i) * 8;

  for (uint8_t mask = 0x80; !(value[i] & mask); mask >>= 1)
    --bits;

  return bits;
}

// Whether a < b, both unsigned big-endian numbers.
bool isLess(const Bytes &a, const Bytes &b) {
  const size_t bitsA = bitLength(a), bitsB = bitLength(b);

  if (bitsA != bitsB)
    return bitsA < bitsB;

  const size_t size = (bitsA + 7) / 8;
  return std::lexicographical_compare(a.end() - static_cast<ptrdiff_t>(size),
                                      a.end(),
                                      b.end() - static_cast<ptrdiff_t>(size),
                                      b.end());
}

} // unnamed namespace

bool checkRSAPublicKey(const RSAPublicKey &key, std::string &error) {
  const size_t bits = bitLength(key.modulus);

  if (bits < 1024 || bits > 8192) {
    error = "RSA keys with a modulus of " + std::to_string(bits) +
            " bits are not supported";
    return false;
  }

  if (key.modulus.empty() || !(key.modulus.back() & 1)) {
    error = "invalid RSA key: the modulus is even";
    return false;
  }

  if (bitLength(key.publicExponent) < 2 ||
      !isLess(key.publicExponent, key.modulus)) {
    error = "invalid RSA key: the public exponent is out of range";
    return false;
  }

  if (!(key.publicExponent.back() & 1)) {
    error = "invalid RSA key: the public exponent is even";
    return false;
  }

  if (bits > 3072 && bitLength(key.publicExponent) > 64) {
    error = "invalid RSA key: the public exponent is too long for a modulus "
            "of " +
            std::to_string(bits) + " bits";
    return false;
  }

  return true;
}

std::vector<const Backend *> getBackends() {
  std::vector<const Backend *> backends;

#ifdef OSXCROSS_TOOLS_CRYPTO_OPENSSL
  backends.push_back(&openssl::getBackend());
#endif
#ifdef OSXCROSS_TOOLS_CRYPTO_BUILTIN
  backends.push_back(&builtin::getBackend());
#endif

  for (size_t i = 0; i < backends.size(); ++i) {
    if (std::string(backends[i]->getName()) == OSXCROSS_TOOLS_DEFAULT_CRYPTO) {
      const Backend *defaultBackend = backends[i];
      backends.erase(backends.begin() + static_cast<ptrdiff_t>(i));
      backends.insert(backends.begin(), defaultBackend);
      break;
    }
  }

  return backends;
}

const Backend *findBackend(const std::string &name) {
  for (const Backend *backend : getBackends()) {
    if (name == backend->getName())
      return backend;
  }

  return nullptr;
}

namespace {

std::atomic<bool> libraryFailed(false);

std::string &programName() {
  static std::string name = "osxcross-tools";
  return name;
}

} // unnamed namespace

void setProgramName(const std::string &name) { programName() = name; }

void reportLibraryError() { libraryFailed = true; }

std::string getLibraryErrorNote() {
  if (!libraryFailed || !findBackend("builtin"))
    return std::string();

  return "note: this error comes from OpenSSL; set "
         "OSXCROSS_TOOLS_CRYPTO=builtin to use the builtin crypto code instead";
}

void exitWithLibraryError(const std::string &error) {
  reportLibraryError();
  std::cerr << programName() << ": " << error << "\n";
  const std::string note = getLibraryErrorNote();

  if (!note.empty())
    std::cerr << programName() << ": " << note << "\n";

  exit(1);
}

const Backend &getBackend() {
  // The choice cannot change while the program runs.
  static const Backend *const Selected = [] {
    const char *name = getenv("OSXCROSS_TOOLS_CRYPTO");

    if (!name || !*name)
      return getBackends().front();

    const Backend *backend = findBackend(name);

    if (!backend) {
      std::cerr << programName()
                << ": OSXCROSS_TOOLS_CRYPTO: the crypto backend '"
                << name << "' is not compiled in\n";
      exit(1);
    }

    return backend;
  }();

  return *Selected;
}

Bytes hash(HashAlgorithm algorithm, const void *data, size_t size) {
  std::unique_ptr<Hasher> hasher = getBackend().createHasher(algorithm);
  Bytes digest;

  if (!hasher)
    return digest;

  digest.resize(getDigestSize(algorithm));
  hasher->update(data, size);
  hasher->finish(digest.data());
  return digest;
}

Bytes hash(HashAlgorithm algorithm, const Bytes &data) {
  return hash(algorithm, data.data(), data.size());
}

} // namespace crypto
