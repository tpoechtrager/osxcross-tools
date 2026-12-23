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

#ifndef OSXCROSS_COMMON_CRYPTO_BUILTIN_BACKEND_H
#define OSXCROSS_COMMON_CRYPTO_BUILTIN_BACKEND_H

// The builtin crypto backend: SHA-1, SHA-2, RSA, ECDSA on P-256,
// P-384 verification and the block ciphers of PKCS#12, written after the
// standards (FIPS 180-4, RFC 8017, FIPS 186-5, RFC 6979, FIPS 197,
// FIPS 46-3, RFC 2268) and textbooks (Knuth, TAOCP vol. 2; Menezes, van
// Oorschot and Vanstone, Handbook of Applied Cryptography; Hankerson,
// Menezes and Vanstone, Guide to Elliptic Curve Cryptography).
//
// Constant run time is not a goal: the time and the memory accesses of the
// RSA and ECDSA operations depend on the private key. The backend gives no
// protection against timing or cache side channels. Neither backend clears
// private keys from memory.
//
// The methods are defined in backend.cpp, rsa.cpp, ecdsa.cpp and
// cipher.cpp.

#include "common/crypto/crypto.h"

namespace crypto {
namespace builtin {

class BuiltinBackend : public Backend {
public:
  // backend.cpp
  const char *getName() const override;
  std::unique_ptr<Hasher> createHasher(
      HashAlgorithm algorithm) const override;

  // rsa.cpp
  bool signRSA(const RSAPrivateKey &key, HashAlgorithm algorithm,
               const uint8_t *digest, size_t digestSize, Bytes &signature,
               std::string &error) const override;
  bool verifyRSA(const RSAPublicKey &key, HashAlgorithm algorithm,
                 const uint8_t *digest, size_t digestSize,
                 const Bytes &signature, std::string &error) const override;

  // ecdsa.cpp
  bool signECDSA(const ECPrivateKey &key, HashAlgorithm algorithm,
                 const uint8_t *digest, size_t digestSize, Bytes &signature,
                 std::string &error) const override;
  bool verifyECDSA(const ECPublicKey &key, HashAlgorithm algorithm,
                   const uint8_t *digest, size_t digestSize,
                   const Bytes &signature, std::string &error) const override;
  bool deriveECPublicKey(const ECPrivateKey &key, ECPublicKey &publicKey,
                         std::string &error) const override;

  // cipher.cpp
  bool decryptCBC(BlockCipher cipher, const Bytes &key, const Bytes &iv,
                  const Bytes &input, Bytes &output,
                  std::string &error) const override;
};

// Checks that 'algorithm' is supported and 'digestSize' fits it; sets
// 'error' otherwise.
bool checkDigest(HashAlgorithm algorithm, size_t digestSize,
                 std::string &error);

} // namespace builtin
} // namespace crypto

#endif // OSXCROSS_COMMON_CRYPTO_BUILTIN_BACKEND_H
