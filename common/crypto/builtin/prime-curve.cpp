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

#include "common/crypto/builtin/prime-curve.h"

#include "common/base/util/bytes.h"

#include <algorithm>
#include <cstring>

namespace crypto {
namespace builtin {

namespace {

BigNum fromHex(const char *hex) {
  util::Bytes bytes;
  util::fromHex(hex, bytes);
  return BigNum::fromBytes(bytes.data(), bytes.size());
}

} // unnamed namespace

// Prime, order, b and coordinates of G (SP 800-186, 3.2.1.3 and 3.2.1.4).
const PrimeCurve &PrimeCurve::p256() {
  static const PrimeCurve Instance(
      "ffffffff00000001000000000000000000000000ffffffffffffffffffffffff",
      "ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551",
      "5ac635d8aa3a93e7b3ebbd55769886bc651d06b0cc53b0f63bce3c3e27d2604b",
      "6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296",
      "4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5");
  return Instance;
}

const PrimeCurve &PrimeCurve::p384() {
  static const PrimeCurve Instance(
      "fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe"
      "ffffffff0000000000000000ffffffff",
      "ffffffffffffffffffffffffffffffffffffffffffffffffc7634d81f4372ddf"
      "581a0db248b0a77aecec196accc52973",
      "b3312fa7e23ee7e4988e056be3f82d19181d9c6efe8141120314088f5013875a"
      "c656398d8a2ed19d2a85c8edd3ec2aef",
      "aa87ca22be8b05378eb1c71ef320ad746e1d3b628ba79b9859f741e082542a38"
      "5502f25dbf55296c3a545e3872760ab7",
      "3617de4a96262c6f5d9e98bf9292dc29f8f41dbd289a147ce9da3113b5f0b8c0"
      "0a60b1ce1d7e819d7a431d7c90ea0e5f");
  return Instance;
}

bool PrimeCurve::isOnCurve(const BigNum &x, const BigNum &y) const {
  if (!(x < field.getModulus()) || !(y < field.getModulus()))
    return false;

  Element ex = toElement(x), ey = toElement(y);
  Element left = multiply(ey, ey);
  Element right = multiply(multiply(ex, ex), ex);
  Element threeX = add(add(ex, ex), ex);
  right = add(subtract(right, threeX), curveB);
  return isEqual(left, right);
}

bool PrimeCurve::multiplyBase(const BigNum &k, BigNum &x, BigNum &y) const {
  return toAffine(multiplyTables(k, generatorTable, BigNum(), generatorTable),
                  x, y);
}

bool PrimeCurve::multiplyAdd(const BigNum &u1, const BigNum &u2,
                            const BigNum &qx, const BigNum &qy, BigNum &x,
                            BigNum &y) const {
  Point table[16];
  makeTable(table, fromAffine(qx, qy));
  return toAffine(multiplyTables(u1, generatorTable, u2, table), x, y);
}

PrimeCurve::PrimeCurve(const char *prime, const char *orderHex, const char *b,
                       const char *gx, const char *gy)
    : field(fromHex(prime)), order(fromHex(orderHex)),
      orderArithmetic(order) {
  curveB = toElement(fromHex(b));
  std::memset(&infinity, 0, sizeof(infinity));
  makeTable(generatorTable, fromAffine(fromHex(gx), fromHex(gy)));
}

PrimeCurve::Element PrimeCurve::toElement(const BigNum &value) const {
  Element e = {{0}};
  field.toMontgomery(e.v, value);
  return e;
}

PrimeCurve::Element PrimeCurve::multiply(const Element &a,
                                       const Element &b) const {
  Element r = {{0}};
  field.multiply(r.v, a.v, b.v);
  return r;
}

PrimeCurve::Element PrimeCurve::add(const Element &a, const Element &b) const {
  Element r = {{0}};
  field.add(r.v, a.v, b.v);
  return r;
}

PrimeCurve::Element PrimeCurve::subtract(const Element &a,
                                       const Element &b) const {
  Element r = {{0}};
  field.subtract(r.v, a.v, b.v);
  return r;
}

bool PrimeCurve::isZero(const Element &a) {
  for (size_t i = 0; i < Limbs; ++i) {
    if (a.v[i])
      return false;
  }

  return true;
}

bool PrimeCurve::isEqual(const Element &a, const Element &b) {
  return std::memcmp(a.v, b.v, sizeof(a.v)) == 0;
}

PrimeCurve::Point
PrimeCurve::fromAffine(const BigNum &x, const BigNum &y) const {
  Point p;
  p.x = toElement(x);
  p.y = toElement(y);
  p.z = toElement(BigNum(1));
  return p;
}

bool PrimeCurve::toAffine(const Point &point, BigNum &x, BigNum &y) const {
  if (isZero(point.z))
    return false;

  // x = X / Z^2, y = Y / Z^3, with Z^-1 = Z^(p - 2).
  const BigNum &p = field.getModulus();
  BigNum zInverse = field.inversePrime(field.fromMontgomery(point.z.v));
  BigNum zInverse2 = field.multiply(zInverse, zInverse);
  BigNum zInverse3 = field.multiply(zInverse2, zInverse);
  x = BigNum::mod(BigNum::multiply(field.fromMontgomery(point.x.v), zInverse2),
                  p);
  y = BigNum::mod(BigNum::multiply(field.fromMontgomery(point.y.v), zInverse3),
                  p);
  return true;
}

PrimeCurve::Point PrimeCurve::doublePoint(const Point &p) const {
  if (isZero(p.z) || isZero(p.y))
    return infinity;

  // a = -3: alpha = 3 * (X - Z^2) * (X + Z^2).
  Element delta = multiply(p.z, p.z);
  Element gamma = multiply(p.y, p.y);
  Element beta = multiply(p.x, gamma);
  Element alpha = multiply(subtract(p.x, delta), add(p.x, delta));
  alpha = add(add(alpha, alpha), alpha);

  Element beta2 = add(beta, beta);
  Element beta4 = add(beta2, beta2);
  Element beta8 = add(beta4, beta4);
  Element gamma2 = multiply(gamma, gamma);
  gamma2 = add(gamma2, gamma2);
  gamma2 = add(gamma2, gamma2);
  Element gamma8 = add(gamma2, gamma2);

  Point r;
  // X3 = alpha^2 - 8 * beta
  r.x = subtract(multiply(alpha, alpha), beta8);
  // Z3 = 2 * Y * Z
  r.z = multiply(p.y, p.z);
  r.z = add(r.z, r.z);
  // Y3 = alpha * (4 * beta - X3) - 8 * gamma^2
  r.y = subtract(multiply(alpha, subtract(beta4, r.x)), gamma8);
  return r;
}

PrimeCurve::Point PrimeCurve::addPoints(const Point &p, const Point &q) const {
  if (isZero(p.z))
    return q;

  if (isZero(q.z))
    return p;

  Element pz2 = multiply(p.z, p.z);
  Element qz2 = multiply(q.z, q.z);
  Element u1 = multiply(p.x, qz2);
  Element u2 = multiply(q.x, pz2);
  Element s1 = multiply(p.y, multiply(q.z, qz2));
  Element s2 = multiply(q.y, multiply(p.z, pz2));
  Element h = subtract(u2, u1);
  Element r = subtract(s2, s1);

  if (isZero(h))
    return isZero(r) ? doublePoint(p) : infinity;

  Element h2 = multiply(h, h);
  Element h3 = multiply(h, h2);
  Element v = multiply(u1, h2);

  Point result;
  // X3 = R^2 - H^3 - 2 * U1 * H^2
  result.x = subtract(subtract(multiply(r, r), h3), add(v, v));
  // Y3 = R * (U1 * H^2 - X3) - S1 * H^3
  result.y = subtract(multiply(r, subtract(v, result.x)), multiply(s1, h3));
  // Z3 = Z1 * Z2 * H
  result.z = multiply(multiply(p.z, q.z), h);
  return result;
}

void PrimeCurve::makeTable(Point (&table)[16], const Point &p) const {
  table[0] = infinity;
  table[1] = p;

  for (size_t i = 2; i < 16; ++i)
    table[i] = i % 2 ? addPoints(table[i - 1], p) : doublePoint(table[i / 2]);
}

PrimeCurve::Point
PrimeCurve::multiplyTables(const BigNum &k1, const Point (&table1)[16],
                          const BigNum &k2, const Point (&table2)[16]) const {
  size_t bits = std::max(k1.bitLength(), k2.bitLength());
  Point acc = infinity;

  for (size_t w = (bits + 3) / 4; w-- > 0;) {
    for (int i = 0; i < 4; ++i)
      acc = doublePoint(acc);

    unsigned d1 = 0, d2 = 0;

    for (unsigned bit = 4; bit-- > 0;) {
      d1 = (d1 << 1) | k1.testBit(4 * w + bit);
      d2 = (d2 << 1) | k2.testBit(4 * w + bit);
    }

    if (d1)
      acc = addPoints(acc, table1[d1]);

    if (d2)
      acc = addPoints(acc, table2[d2]);
  }

  return acc;
}

} // namespace builtin
} // namespace crypto
