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

#ifndef OSXCROSS_CODESIGN_CRYPTO_BUILTIN_BIGNUM_H
#define OSXCROSS_CODESIGN_CRYPTO_BUILTIN_BIGNUM_H

// Non-negative integers of arbitrary size and Montgomery arithmetic for
// odd moduli. The algorithms follow Knuth, TAOCP vol. 2, 4.3.1, and the
// Handbook of Applied Cryptography (HAC), chapter 14.
// Nothing here runs in constant time (see backend.h).

#include <cstddef>
#include <cstdint>
#include <vector>

namespace crypto {
namespace builtin {

typedef uint32_t Limb;
typedef uint64_t DoubleLimb;
static const unsigned LimbBits = 32;

class BigNum {
public:
  BigNum() {}
  explicit BigNum(Limb value);

  // Big-endian, leading zeros are allowed.
  static BigNum fromBytes(const uint8_t *data, size_t size);
  // Writes the value big-endian into exactly 'size' bytes. Returns false
  // if it does not fit.
  bool toBytes(uint8_t *data, size_t size) const;

  bool isZero() const { return limbs.empty(); }
  bool isOdd() const { return !limbs.empty() && (limbs[0] & 1); }
  size_t bitLength() const;
  size_t byteLength() const { return (bitLength() + 7) / 8; }
  bool testBit(size_t bit) const;

  // Limbs are little-endian; the most significant limb is not zero.
  const std::vector<Limb> &getLimbs() const { return limbs; }
  // Takes limbs in any form and removes leading zero limbs.
  static BigNum fromLimbs(const Limb *data, size_t size);

  // -1, 0 or 1.
  static int compare(const BigNum &a, const BigNum &b);

  static BigNum add(const BigNum &a, const BigNum &b);
  // a - b; a must not be less than b.
  static BigNum subtract(const BigNum &a, const BigNum &b);
  static BigNum multiply(const BigNum &a, const BigNum &b);
  // Knuth's algorithm D. 'divisor' must not be zero. 'quotient' may be
  // null.
  static void divide(const BigNum &dividend, const BigNum &divisor,
                     BigNum *quotient, BigNum &remainder);
  static BigNum mod(const BigNum &a, const BigNum &modulus);
  // The value shifted right by 'bits'.
  BigNum shiftRight(size_t bits) const;

private:
  void normalize();

  std::vector<Limb> limbs;
};

inline bool operator==(const BigNum &a, const BigNum &b) {
  return BigNum::compare(a, b) == 0;
}

inline bool operator!=(const BigNum &a, const BigNum &b) {
  return BigNum::compare(a, b) != 0;
}

inline bool operator<(const BigNum &a, const BigNum &b) {
  return BigNum::compare(a, b) < 0;
}

inline bool operator>=(const BigNum &a, const BigNum &b) {
  return BigNum::compare(a, b) >= 0;
}

// Arithmetic modulo an odd modulus m > 1 with Montgomery multiplication
// (HAC 14.3.2). With R = 2^(32 * size()), the Montgomery form of x is
// x * R mod m. The raw functions work on arrays of exactly size() limbs
// whose values are less than m.
class Montgomery {
public:
  // 'modulus' must be odd and greater than 1.
  explicit Montgomery(const BigNum &modulus);

  const BigNum &getModulus() const { return modulus; }
  size_t size() const { return limbCount; }

  // r = a * b * R^-1 mod m. 'r' may be the same array as 'a' or 'b'.
  void multiply(Limb *r, const Limb *a, const Limb *b) const;
  // a mod m in Montgomery form, as size() limbs.
  void toMontgomery(Limb *r, const BigNum &a) const;
  // The normal form of a value in Montgomery form.
  BigNum fromMontgomery(const Limb *a) const;
  // r = (a + b) mod m and r = (a - b) mod m.
  void add(Limb *r, const Limb *a, const Limb *b) const;
  void subtract(Limb *r, const Limb *a, const Limb *b) const;

  // base^exponent mod m with a left-to-right k-ary method (HAC 14.82).
  // 'base' may be larger than m.
  BigNum power(const BigNum &base, const BigNum &exponent) const;
  // (a * b) mod m.
  BigNum multiply(const BigNum &a, const BigNum &b) const;
  // a^-1 mod m by Fermat's little theorem. Only valid for a prime modulus;
  // returns zero for a = 0 mod m.
  BigNum inversePrime(const BigNum &a) const;

private:
  BigNum modulus;
  size_t limbCount;
  // -m^-1 mod 2^32.
  Limb mInverse;
  // R^2 mod m, size() limbs.
  std::vector<Limb> rSquared;
  // R mod m (1 in Montgomery form), size() limbs.
  std::vector<Limb> one;
};

} // namespace builtin
} // namespace crypto

#endif // OSXCROSS_CODESIGN_CRYPTO_BUILTIN_BIGNUM_H
