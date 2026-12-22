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

#ifndef OSXCROSS_COMMON_CRYPTO_BUILTIN_PRIME_CURVE_H
#define OSXCROSS_COMMON_CRYPTO_BUILTIN_PRIME_CURVE_H

// P-256 and P-384 (SP 800-186, 3.2.1.3 and 3.2.1.4) share the equation
// y^2 = x^3 - 3x + b over different prime fields. Points
// are computed in Jacobian coordinates with the formulas of Hankerson,
// Menezes and Vanstone, "Guide to Elliptic Curve Cryptography", 3.2.2.
// Nothing here runs in constant time (see backend.h).

#include "common/crypto/builtin/bignum.h"

namespace crypto {
namespace builtin {

class PrimeCurve {
public:
  static const PrimeCurve &p256();
  static const PrimeCurve &p384();

  // The order n of the base point G (the cofactor is 1).
  const BigNum &getOrder() const { return order; }
  const Montgomery &getOrderArithmetic() const { return orderArithmetic; }

  // Whether (x, y) is a point of the curve with 0 <= x, y < p.
  bool isOnCurve(const BigNum &x, const BigNum &y) const;
  // The affine coordinates of k * G. Returns false for the point at
  // infinity.
  bool multiplyBase(const BigNum &k, BigNum &x, BigNum &y) const;
  // The affine coordinates of u1 * G + u2 * Q, where Q = (qx, qy) is a
  // point of the curve. Returns false for the point at infinity.
  bool multiplyAdd(const BigNum &u1, const BigNum &u2, const BigNum &qx,
                   const BigNum &qy, BigNum &x, BigNum &y) const;

private:
  static const size_t Limbs = 48 / sizeof(Limb);

  // A field element in Montgomery form.
  struct Element {
    Limb v[Limbs];
  };

  // (X, Y, Z) stands for the affine point (X / Z^2, Y / Z^3); Z = 0 is the
  // point at infinity.
  struct Point {
    Element x, y, z;
  };

  PrimeCurve(const char *prime, const char *orderHex, const char *b,
             const char *gx, const char *gy);

  Element toElement(const BigNum &value) const;
  Element multiply(const Element &a, const Element &b) const;
  Element add(const Element &a, const Element &b) const;
  Element subtract(const Element &a, const Element &b) const;
  static bool isZero(const Element &a);
  static bool isEqual(const Element &a, const Element &b);

  Point fromAffine(const BigNum &x, const BigNum &y) const;
  bool toAffine(const Point &point, BigNum &x, BigNum &y) const;
  Point doublePoint(const Point &p) const;
  Point addPoints(const Point &p, const Point &q) const;
  // table[i] = i * p for i < 16.
  void makeTable(Point (&table)[16], const Point &p) const;
  // k1 * table1[1] + k2 * table2[1], four bits of both scalars at a time
  // (Shamir's trick, HAC 14.88, with a window of four bits).
  Point multiplyTables(const BigNum &k1, const Point (&table1)[16],
                       const BigNum &k2, const Point (&table2)[16]) const;

  Montgomery field;
  BigNum order;
  Montgomery orderArithmetic;
  Element curveB;
  Point infinity;
  Point generatorTable[16];
};

} // namespace builtin
} // namespace crypto

#endif // OSXCROSS_COMMON_CRYPTO_BUILTIN_PRIME_CURVE_H
