/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_CODESIGN_CRYPTO_BUILTIN_CIPHER_H
#define OSXCROSS_CODESIGN_CRYPTO_BUILTIN_CIPHER_H

// The block ciphers of PKCS#12 files, decryption only: AES after FIPS 197,
// TDEA after NIST SP 800-67 (DES as in FIPS 46-3), RC2 after RFC 2268.
// Each class expands its key in the constructor; decryptBlock() then
// decrypts one block of BlockSize bytes.

#include <cstddef>
#include <cstdint>

namespace crypto {
namespace builtin {

class Aes {
public:
  static constexpr size_t BlockSize = 16;

  // 'keySize' is 16, 24 or 32.
  Aes(const uint8_t *key, size_t keySize);
  void decryptBlock(const uint8_t *in, uint8_t *out) const;

private:
  unsigned rounds;
  uint8_t roundKeys[15][16];
};

class TripleDes {
public:
  static constexpr size_t BlockSize = 8;

  // 24 bytes: the keys of the three DES operations.
  explicit TripleDes(const uint8_t *key);
  void decryptBlock(const uint8_t *in, uint8_t *out) const;

private:
  uint64_t subkeys[3][16];
};

class Rc2 {
public:
  static constexpr size_t BlockSize = 8;

  // 'keySize' is 1 to 128; the effective key length is 8 * keySize bits.
  Rc2(const uint8_t *key, size_t keySize);
  void decryptBlock(const uint8_t *in, uint8_t *out) const;

private:
  uint16_t expandedKey[64];
};

} // namespace builtin
} // namespace crypto

#endif // OSXCROSS_CODESIGN_CRYPTO_BUILTIN_CIPHER_H
